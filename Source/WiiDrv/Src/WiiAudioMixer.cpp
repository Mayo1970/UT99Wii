#include "WiiAudio.h"
#include "WiiAdpcm.h"

#include <asndlib.h>
#include <ogc/cache.h>
#include <ogc/lwp.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>
#include <ogc/semaphore.h>
#include <stdio.h>
#include <string.h>
#include <xmp.h>

// One ASND tick reads 1024 frames, so each tick reads exactly one block of the ring.
static const INT WiiAudioBlockFrames = 1024;
static const INT WiiAudioBlockBytes = WiiAudioBlockFrames * 2 * sizeof(SWORD);
static const DWORD WiiAudioBlockCount = 4;
// The DSP can read ahead into the next block, so the mixer stays two blocks in front.
static const DWORD WiiAudioLeadBlocks = 2;
static const INT WiiAudioFadeFrames = 240;
static const INT WiiAudioLimiterFrames = 64;
static const INT WiiAudioLimiterSteps = WiiAudioBlockFrames / WiiAudioLimiterFrames;
static const INT WiiAudioUnityGain = 32768;
static const INT WiiAudioCeiling = 32000;

struct FWiiMixerVoice
{
	const FWiiAudioSample* Sample;
	DWORD Frame;
	DWORD Fraction;
	DWORD Step;
	DWORD Generation;
	// Gains are Q15 with 15 more bits, so a slow ramp keeps its small steps.
	INT GainLeft;
	INT GainRight;
	INT TargetLeft;
	INT TargetRight;
	INT RampFrames;
	UBOOL Active;
	UBOOL Stopping;
	DWORD AdpcmBlock;
	SWORD AdpcmCache[WII_ADPCM_BLOCK_FRAMES];
};

static SWORD WiiAudioBlocks[WiiAudioBlockCount][WiiAudioBlockFrames*2] __attribute__((aligned(32)));
static INT WiiAudioAccumulator[WiiAudioBlockFrames*2];
static FWiiMixerVoice WiiAudioVoices[WII_AUDIO_VOICES];
static u8 WiiAudioThreadStack[32*1024] __attribute__((aligned(32)));
static volatile DWORD WiiAudioTicks = 0;
static volatile UBOOL WiiAudioRunThread = 0;
static volatile UBOOL WiiAudioASNDStarted = 0;
static UBOOL WiiAudioMutexReady = 0;
static UBOOL WiiAudioSemaphoreReady = 0;
static UBOOL WiiAudioThreadReady = 0;
static mutex_t WiiAudioMutex;
static sem_t WiiAudioSemaphore;
static lwp_t WiiAudioThread;
static INT WiiAudioLimiterGain = WiiAudioUnityGain;
static xmp_context WiiAudioMusicContext = NULL;
static struct xmp_frame_info WiiAudioMusicFrameInfo;
static INT WiiAudioMusicFrameOffset = 0;
static INT WiiAudioMusicFrameCount = 0;
static INT WiiAudioMusicGain = 0;
static INT WiiAudioMusicTargetGain = 0;
static INT WiiAudioMusicOrder = -1;
static UBOOL WiiAudioMusicPlaying = 0;

#ifdef UT99WII_AUDIO_TEST
static FWiiAudioStats WiiAudioStatistics;
#endif

static FWiiMixerVoice* WiiAudioGetVoice( FWiiAudioHandle Handle )
{
	DWORD Index = Handle & (WII_AUDIO_VOICES-1);
	FWiiMixerVoice& Voice = WiiAudioVoices[Index];
	return Handle && Voice.Active && Voice.Generation==Handle/WII_AUDIO_VOICES ? &Voice : NULL;
}

// Interrupt context: called before each DSP pass, which reads block WiiAudioTicks-1.
static void WiiAudioTickCallback()
{
	++WiiAudioTicks;
	LWP_SemPost( WiiAudioSemaphore );
}

template< class T, INT SHIFT, INT CHANNELS >
static void WiiAudioMixRun( FWiiMixerVoice& Voice, INT* Out, INT Count, INT RampLeft, INT RampRight )
{
	const FWiiAudioSample& Sample = *Voice.Sample;
	const T* Data = (const T*)Sample.Data;
	DWORD End = Sample.Loop ? Sample.LoopEnd : Sample.Frames;
	DWORD Frame = Voice.Frame;
	DWORD Fraction = Voice.Fraction;
	DWORD StepFrames = Voice.Step >> 16;
	DWORD StepFraction = Voice.Step & 0xffff;
	INT GainLeft = Voice.GainLeft;
	INT GainRight = Voice.GainRight;
	for( ; Count>0; --Count, Out+=2 )
	{
		if( Frame>=End )
		{
			if( !Sample.Loop )
			{
				Voice.Active = 0;
				break;
			}
			Frame = Sample.LoopStart + (Frame-End) % (End-Sample.LoopStart);
		}
		DWORD Next = Frame+1;
		if( Next>=End )
			Next = Sample.Loop ? Sample.LoopStart : Frame;
		// A 15-bit fraction keeps the product of a full-scale jump inside 32 bits.
		INT Blend = Fraction >> 1;
		INT Left0 = (INT)Data[Frame*CHANNELS] * (1<<SHIFT);
		INT Left = Left0 + ((((INT)Data[Next*CHANNELS] * (1<<SHIFT) - Left0) * Blend) >> 15);
		INT Right = Left;
		if( CHANNELS==2 )
		{
			INT Right0 = (INT)Data[Frame*2+1] * (1<<SHIFT);
			Right = Right0 + ((((INT)Data[Next*2+1] * (1<<SHIFT) - Right0) * Blend) >> 15);
		}
		Out[0] += (Left * (GainLeft>>15)) >> 15;
		Out[1] += (Right * (GainRight>>15)) >> 15;
		GainLeft += RampLeft;
		GainRight += RampRight;
		Fraction += StepFraction;
		Frame += StepFrames + (Fraction>>16);
		Fraction &= 0xffff;
	}
	Voice.Frame = Frame;
	Voice.Fraction = Fraction;
	Voice.GainLeft = GainLeft;
	Voice.GainRight = GainRight;
}

static inline INT WiiAudioAdpcmFrame( FWiiMixerVoice& Voice, DWORD Frame )
{
	DWORD Block = Frame / WII_ADPCM_BLOCK_FRAMES;
	const BYTE* Data = (const BYTE*)Voice.Sample->Data + Block*WII_ADPCM_BLOCK_BYTES;
	if( Block!=Voice.AdpcmBlock )
	{
		// A block's first frame is in its header: reading across a block edge does not decode the next block.
		if( Frame % WII_ADPCM_BLOCK_FRAMES == 0 )
			return *(const SWORD*)Data;
		WiiAdpcmDecodeBlock( Data, Min<DWORD>(WII_ADPCM_BLOCK_FRAMES,Voice.Sample->Frames-Block*WII_ADPCM_BLOCK_FRAMES), Voice.AdpcmCache );
		Voice.AdpcmBlock = Block;
	}
	return Voice.AdpcmCache[Frame % WII_ADPCM_BLOCK_FRAMES];
}

// Same as WiiAudioMixRun above for a mono ADPCM sample.
static void WiiAudioMixRunAdpcm( FWiiMixerVoice& Voice, INT* Out, INT Count, INT RampLeft, INT RampRight )
{
	const FWiiAudioSample& Sample = *Voice.Sample;
	DWORD End = Sample.Loop ? Sample.LoopEnd : Sample.Frames;
	DWORD Frame = Voice.Frame;
	DWORD Fraction = Voice.Fraction;
	DWORD StepFrames = Voice.Step >> 16;
	DWORD StepFraction = Voice.Step & 0xffff;
	INT GainLeft = Voice.GainLeft;
	INT GainRight = Voice.GainRight;
	for( ; Count>0; --Count, Out+=2 )
	{
		if( Frame>=End )
		{
			if( !Sample.Loop )
			{
				Voice.Active = 0;
				break;
			}
			Frame = Sample.LoopStart + (Frame-End) % (End-Sample.LoopStart);
		}
		DWORD Next = Frame+1;
		if( Next>=End )
			Next = Sample.Loop ? Sample.LoopStart : Frame;
		INT Blend = Fraction >> 1;
		INT Value0 = WiiAudioAdpcmFrame( Voice, Frame );
		INT Value = Value0 + (((WiiAudioAdpcmFrame( Voice, Next ) - Value0) * Blend) >> 15);
		Out[0] += (Value * (GainLeft>>15)) >> 15;
		Out[1] += (Value * (GainRight>>15)) >> 15;
		GainLeft += RampLeft;
		GainRight += RampRight;
		Fraction += StepFraction;
		Frame += StepFrames + (Fraction>>16);
		Fraction &= 0xffff;
	}
	Voice.Frame = Frame;
	Voice.Fraction = Fraction;
	Voice.GainLeft = GainLeft;
	Voice.GainRight = GainRight;
}

static void WiiAudioMixRun( FWiiMixerVoice& Voice, INT* Out, INT Count, INT RampLeft, INT RampRight )
{
	if( Voice.Sample->BitsPerSample==4 )
		WiiAudioMixRunAdpcm( Voice, Out, Count, RampLeft, RampRight );
	else if( Voice.Sample->BitsPerSample==8 )
	{
		if( Voice.Sample->Channels==2 )
			WiiAudioMixRun<SBYTE,8,2>( Voice, Out, Count, RampLeft, RampRight );
		else
			WiiAudioMixRun<SBYTE,8,1>( Voice, Out, Count, RampLeft, RampRight );
	}
	else if( Voice.Sample->Channels==2 )
		WiiAudioMixRun<SWORD,0,2>( Voice, Out, Count, RampLeft, RampRight );
	else
		WiiAudioMixRun<SWORD,0,1>( Voice, Out, Count, RampLeft, RampRight );
}

static void WiiAudioMixVoice( FWiiMixerVoice& Voice )
{
	INT Done = 0;
	if( Voice.RampFrames>0 )
	{
		Done = Voice.RampFrames;
		WiiAudioMixRun( Voice, WiiAudioAccumulator, Done,
			(Voice.TargetLeft-Voice.GainLeft)/Done, (Voice.TargetRight-Voice.GainRight)/Done );
		Voice.RampFrames = 0;
		Voice.GainLeft = Voice.TargetLeft;
		Voice.GainRight = Voice.TargetRight;
	}
	if( Voice.Stopping )
		Voice.Active = 0;
	if( !Voice.Active || Done==WiiAudioBlockFrames )
		return;
	if( Voice.GainLeft || Voice.GainRight )
	{
		WiiAudioMixRun( Voice, WiiAudioAccumulator+Done*2, WiiAudioBlockFrames-Done, 0, 0 );
		return;
	}
	// A silent voice only moves on, so a sound out of range costs nothing.
	QWORD Position = ((QWORD)Voice.Frame<<16) + Voice.Fraction + (QWORD)Voice.Step*(WiiAudioBlockFrames-Done);
	Voice.Frame = (DWORD)(Position>>16);
	Voice.Fraction = (DWORD)Position & 0xffff;
	if( !Voice.Sample->Loop && Voice.Frame>=Voice.Sample->Frames )
		Voice.Active = 0;
}

static void WiiAudioMixMusic()
{
	if( !WiiAudioMusicContext || !WiiAudioMusicPlaying )
		return;
	if( WiiAudioMusicGain==0 && WiiAudioMusicTargetGain==0 )
		return;

#ifdef UT99WII_AUDIO_TEST
	u64 StartTime = gettime();
#endif
	INT Gain = WiiAudioMusicGain;
	INT TargetGain = WiiAudioMusicTargetGain;
	INT GainDelta = TargetGain-Gain;
	INT Written = 0;
	while( Written < WiiAudioBlockFrames )
	{
		if( WiiAudioMusicFrameOffset >= WiiAudioMusicFrameCount )
		{
			WiiAudioMusicFrameOffset = WiiAudioMusicFrameCount = 0;
			if( !xmp_play_frame(WiiAudioMusicContext) )
			{
				xmp_get_frame_info( WiiAudioMusicContext, &WiiAudioMusicFrameInfo );
				WiiAudioMusicFrameCount = WiiAudioMusicFrameInfo.buffer_size/(INT)(2*sizeof(SWORD));
				WiiAudioMusicOrder = WiiAudioMusicFrameInfo.pos;
			}
			if( WiiAudioMusicFrameCount<=0 )
			{
				WiiAudioMusicFrameCount = 0;
				WiiAudioMusicPlaying = 0;
				break;
			}
		}
		INT Count = Min( WiiAudioBlockFrames-Written, WiiAudioMusicFrameCount-WiiAudioMusicFrameOffset );
		const SWORD* Source = (const SWORD*)WiiAudioMusicFrameInfo.buffer + WiiAudioMusicFrameOffset*2;
		INT* Out = WiiAudioAccumulator + Written*2;
		for( INT i=0; i<Count; ++i )
		{
			INT FrameGain = Gain + ((GainDelta*(Written+i+1)) >> 10);
			// 14, not 15: the player output is at half level (XMP_PLAYER_AMP).
			INT Left = (Source[i*2]*FrameGain) >> 14;
			INT Right = (Source[i*2+1]*FrameGain) >> 14;
			Out[i*2] += Left;
			Out[i*2+1] += Right;
#ifdef UT99WII_AUDIO_TEST
			WiiAudioStatistics.MusicPeak = Max( WiiAudioStatistics.MusicPeak, (DWORD)Max(Abs(Left),Abs(Right)) );
			WiiAudioStatistics.MusicSumSquares += (SQWORD)Left*Left + (SQWORD)Right*Right;
			WiiAudioStatistics.MusicRawSumSquares += (SQWORD)Source[i*2]*Source[i*2] + (SQWORD)Source[i*2+1]*Source[i*2+1];
			WiiAudioStatistics.MusicClippedSamples += Abs((INT)Source[i*2])>=32767;
			WiiAudioStatistics.MusicClippedSamples += Abs((INT)Source[i*2+1])>=32767;
#endif
		}
		WiiAudioMusicFrameOffset += Count;
		Written += Count;
	}
	WiiAudioMusicGain = TargetGain;
#ifdef UT99WII_AUDIO_TEST
	DWORD RenderTime = (DWORD)ticks_to_microsecs(gettime()-StartTime);
	WiiAudioStatistics.MusicMaxRenderMicroseconds = Max( WiiAudioStatistics.MusicMaxRenderMicroseconds, RenderTime );
	WiiAudioStatistics.MusicTotalRenderMicroseconds += RenderTime;
	WiiAudioStatistics.MusicOrder = WiiAudioMusicOrder;
#endif
}

static void WiiAudioMixBlock( SWORD* Output )
{
#ifdef UT99WII_AUDIO_TEST
	u64 StartTime = gettime();
#endif
	memset( WiiAudioAccumulator, 0, sizeof(WiiAudioAccumulator) );
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		if( WiiAudioVoices[i].Active )
			WiiAudioMixVoice( WiiAudioVoices[i] );
	WiiAudioMixMusic();

	INT Targets[WiiAudioLimiterSteps+1];
	for( INT i=0; i<WiiAudioLimiterSteps; ++i )
	{
		INT Peak = 0;
		const INT* Mix = WiiAudioAccumulator + i*WiiAudioLimiterFrames*2;
		for( INT j=0; j<WiiAudioLimiterFrames*2; ++j )
			Peak = Max( Peak, Abs(Mix[j]) );
		Targets[i] = Peak>WiiAudioCeiling ? (INT)(((SQWORD)WiiAudioCeiling*WiiAudioUnityGain)/Peak) : WiiAudioUnityGain;
	}
	Targets[WiiAudioLimiterSteps] = WiiAudioUnityGain;

	INT Gain = WiiAudioLimiterGain;
	for( INT i=0; i<WiiAudioLimiterSteps; ++i )
	{
		// Attack one step ahead of the peak; release over about 150 ms.
		INT Target = Min( Targets[i], Targets[i+1] );
		INT NewGain = Target<Gain ? Target : Gain + (Target-Gain+111)/112;
		const INT* Mix = WiiAudioAccumulator + i*WiiAudioLimiterFrames*2;
		SWORD* Out = Output + i*WiiAudioLimiterFrames*2;
		for( INT j=0; j<WiiAudioLimiterFrames; ++j )
		{
			INT Left = Mix[j*2], Right = Mix[j*2+1];
			if( Gain!=WiiAudioUnityGain || NewGain!=WiiAudioUnityGain )
			{
				INT FrameGain = Gain + (((NewGain-Gain)*(j+1)) >> 6);
				Left = (INT)(((SQWORD)Left*FrameGain) >> 15);
				Right = (INT)(((SQWORD)Right*FrameGain) >> 15);
			}
			Out[j*2] = (SWORD)Clamp( Left, -32768, 32767 );
			Out[j*2+1] = (SWORD)Clamp( Right, -32768, 32767 );
		}
		Gain = NewGain;
	}
	WiiAudioLimiterGain = Gain;
	DCFlushRange( Output, WiiAudioBlockBytes );

#ifdef UT99WII_AUDIO_TEST
	for( INT i=0; i<WiiAudioBlockFrames; ++i )
	{
		INT Left = Output[i*2], Right = Output[i*2+1];
		WiiAudioStatistics.PeakLeft = Max( WiiAudioStatistics.PeakLeft, (DWORD)Abs(Left) );
		WiiAudioStatistics.PeakRight = Max( WiiAudioStatistics.PeakRight, (DWORD)Abs(Right) );
		WiiAudioStatistics.SumSquaresLeft += (DWORD)(Left*Left);
		WiiAudioStatistics.SumSquaresRight += (DWORD)(Right*Right);
		WiiAudioStatistics.ClippedFrames += Abs(Left)>=32767 || Abs(Right)>=32767;
	}
	++WiiAudioStatistics.BlocksMixed;
	WiiAudioStatistics.MaxMixMicroseconds = Max( WiiAudioStatistics.MaxMixMicroseconds, (DWORD)ticks_to_microsecs(gettime()-StartTime) );
#endif
}

static void* WiiAudioMixerThread( void* Unused )
{
	DWORD Mixed = WiiAudioLeadBlocks;
	while( WiiAudioRunThread )
	{
		LWP_SemWait( WiiAudioSemaphore );
		DWORD Ticks = WiiAudioTicks;
		INT Late = (INT)(Ticks-Mixed);
		if( Late>0 )
		{
			Mixed = Ticks;
#ifdef UT99WII_AUDIO_TEST
			WiiAudioStatistics.Underruns += Late;
#endif
		}
		while( WiiAudioRunThread && Mixed!=Ticks+WiiAudioLeadBlocks )
		{
			LWP_MutexLock( WiiAudioMutex );
			WiiAudioMixBlock( WiiAudioBlocks[Mixed%WiiAudioBlockCount] );
			LWP_MutexUnlock( WiiAudioMutex );
			++Mixed;
		}
	}
	return NULL;
}

UBOOL WiiAudioMixerInit()
{
	if( WiiAudioThreadReady )
		return 1;
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		WiiAudioVoices[i].Active = 0;
	WiiAudioLimiterGain = WiiAudioUnityGain;
	WiiAudioTicks = 0;
	if( LWP_MutexInit(&WiiAudioMutex,false) )
		return 0;
	WiiAudioMutexReady = 1;
	if( LWP_SemInit(&WiiAudioSemaphore,0,4) )
	{
		WiiAudioMixerShutdown();
		return 0;
	}
	WiiAudioSemaphoreReady = 1;
	WiiAudioRunThread = 1;
	if( LWP_CreateThread(&WiiAudioThread,WiiAudioMixerThread,NULL,WiiAudioThreadStack,sizeof(WiiAudioThreadStack),90) )
	{
		WiiAudioMixerShutdown();
		return 0;
	}
	WiiAudioThreadReady = 1;
	memset( WiiAudioBlocks, 0, sizeof(WiiAudioBlocks) );
	DCFlushRange( WiiAudioBlocks, sizeof(WiiAudioBlocks) );
	ASND_Init();
	WiiAudioASNDStarted = 1;
	// Set while ASND is paused, so that the first tick reads block 0.
	if( ASND_SetInfiniteVoice(0,VOICE_STEREO_16BIT,48000,0,WiiAudioBlocks,sizeof(WiiAudioBlocks),255,255)!=SND_OK )
	{
		WiiAudioMixerShutdown();
		return 0;
	}
	ASND_SetCallback( WiiAudioTickCallback );
	ASND_Pause( 0 );
	return 1;
}

void WiiAudioStopDMA()
{
	// No lock and no join: after a crash the main thread can still hold the mutex.
	WiiAudioRunThread = 0;
	if( !WiiAudioASNDStarted )
		return;
	WiiAudioASNDStarted = 0;
	ASND_SetCallback( NULL );
	ASND_StopVoice( 0 );
	ASND_Pause( 1 );
	ASND_End();
}

void WiiAudioMixerShutdown()
{
	WiiAudioRunThread = 0;
	if( WiiAudioThreadReady )
	{
		LWP_SemPost( WiiAudioSemaphore );
		LWP_JoinThread( WiiAudioThread, NULL );
		WiiAudioThreadReady = 0;
	}
	WiiAudioStopDMA();
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		WiiAudioVoices[i].Active = 0;
	if( WiiAudioSemaphoreReady )
		LWP_SemDestroy( WiiAudioSemaphore );
	if( WiiAudioMutexReady )
		LWP_MutexDestroy( WiiAudioMutex );
	WiiAudioSemaphoreReady = WiiAudioMutexReady = 0;
}

static void WiiAudioLock()
{
	if( WiiAudioMutexReady )
		LWP_MutexLock( WiiAudioMutex );
}

static void WiiAudioUnlock()
{
	if( WiiAudioMutexReady )
		LWP_MutexUnlock( WiiAudioMutex );
}

static void WiiAudioFade( FWiiMixerVoice& Voice )
{
	Voice.TargetLeft = Voice.TargetRight = 0;
	Voice.RampFrames = WiiAudioFadeFrames;
	Voice.Stopping = 1;
}

FWiiAudioHandle WiiAudioStart( const FWiiAudioSample* Sample, DWORD Step, INT GainLeft, INT GainRight )
{
	if( !Sample || !Sample->Frames || !WiiAudioRunThread )
		return 0;
	FWiiAudioHandle Result = 0;
	WiiAudioLock();
	for( INT i=0; i<WII_AUDIO_VOICES && !Result; ++i )
	{
		FWiiMixerVoice& Voice = WiiAudioVoices[i];
		if( Voice.Active )
			continue;
		Voice.Generation = Voice.Generation>=0xffffffffu/WII_AUDIO_VOICES-1 ? 1 : Voice.Generation+1;
		Voice.Sample = Sample;
		Voice.AdpcmBlock = 0xffffffffu;
		Voice.Frame = Voice.Fraction = 0;
		Voice.Step = Max<DWORD>( Step, 1 );
		Voice.GainLeft = Voice.TargetLeft = Clamp(GainLeft,-32767,32767) * 32768;
		Voice.GainRight = Voice.TargetRight = Clamp(GainRight,-32767,32767) * 32768;
		Voice.RampFrames = 0;
		Voice.Stopping = 0;
		Voice.Active = 1;
		Result = Voice.Generation*WII_AUDIO_VOICES + i;
	}
	WiiAudioUnlock();
	return Result;
}

void WiiAudioUpdate( FWiiAudioHandle Handle, DWORD Step, INT GainLeft, INT GainRight )
{
	WiiAudioLock();
	FWiiMixerVoice* Voice = WiiAudioGetVoice( Handle );
	if( Voice && !Voice->Stopping )
	{
		Voice->Step = Max<DWORD>( Step, 1 );
		Voice->TargetLeft = Clamp(GainLeft,-32767,32767) * 32768;
		Voice->TargetRight = Clamp(GainRight,-32767,32767) * 32768;
		Voice->RampFrames = Voice->GainLeft!=Voice->TargetLeft || Voice->GainRight!=Voice->TargetRight ? WiiAudioBlockFrames : 0;
	}
	WiiAudioUnlock();
}

void WiiAudioStop( FWiiAudioHandle Handle )
{
	WiiAudioLock();
	FWiiMixerVoice* Voice = WiiAudioGetVoice( Handle );
	if( Voice )
		WiiAudioFade( *Voice );
	WiiAudioUnlock();
}

UBOOL WiiAudioFinished( FWiiAudioHandle Handle )
{
	WiiAudioLock();
	UBOOL Finished = WiiAudioGetVoice(Handle)==NULL;
	WiiAudioUnlock();
	return Finished;
}

void WiiAudioStopSample( const FWiiAudioSample* Sample )
{
	// No fade: the caller frees the sample data next.
	WiiAudioLock();
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		if( WiiAudioVoices[i].Sample==Sample )
			WiiAudioVoices[i].Active = 0;
	WiiAudioUnlock();
}

void WiiAudioStopAll()
{
	WiiAudioLock();
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		if( WiiAudioVoices[i].Active )
			WiiAudioFade( WiiAudioVoices[i] );
	WiiAudioUnlock();
}

void* WiiAudioMusicLoad( const void* Data, INT Size )
{
	if( !Data || Size<=0 )
		return NULL;
	xmp_context Context = xmp_create_context();
	if( !Context )
		return NULL;
	(void)xmp_set_player( Context, XMP_PLAYER_VOICES, XMP_MAX_CHANNELS );
	if( xmp_load_module_from_memory(Context,Data,(long)Size)<0
	|| xmp_start_player(Context,48000,0)<0 )
	{
		xmp_free_context( Context );
		return NULL;
	}
	return (void*)Context;
}

struct FWiiMusicStream
{
	FArchive* Ar;
	INT Start;
	INT Size;
	INT Pos;
};

static unsigned long WiiMusicStreamRead( void* Dest, unsigned long Len, unsigned long Count, void* Priv )
{
	FWiiMusicStream* S = (FWiiMusicStream*)Priv;
	if( !Len || S->Pos>=S->Size )
		return 0;
	unsigned long Items = Count;
	if( Items > (unsigned long)(S->Size-S->Pos)/Len )
		Items = (unsigned long)(S->Size-S->Pos)/Len;
	INT Bytes = (INT)(Items*Len);
	if( Bytes<=0 )
		return 0;
	if( S->Ar->Tell()!=S->Start+S->Pos )
		S->Ar->Seek( S->Start+S->Pos );
	S->Ar->Serialize( Dest, Bytes );
	S->Pos += Bytes;
	return Items;
}

static int WiiMusicStreamSeek( void* Priv, long Offset, int Whence )
{
	FWiiMusicStream* S = (FWiiMusicStream*)Priv;
	long Base = Whence==SEEK_CUR ? S->Pos : Whence==SEEK_END ? S->Size : 0;
	long NewPos = Base + Offset;
	if( NewPos<0 || NewPos>S->Size )
		return -1;
	S->Pos = (INT)NewPos;
	return 0;
}

static long WiiMusicStreamTell( void* Priv )
{
	return ((FWiiMusicStream*)Priv)->Pos;
}

static int WiiMusicStreamClose( void* )
{
	return 0;
}

// Reads the song through the package file: a 2-3 MB song buffer often finds no free block after a few maps.
void* WiiAudioMusicLoadStream( FArchive& Ar, INT Size )
{
	if( Size<=0 )
		return NULL;
	FWiiMusicStream Stream = { &Ar, Ar.Tell(), Size, 0 };
	xmp_callbacks Callbacks = { WiiMusicStreamRead, WiiMusicStreamSeek, WiiMusicStreamTell, WiiMusicStreamClose };
	xmp_context Context = xmp_create_context();
	if( !Context )
		return NULL;
	(void)xmp_set_player( Context, XMP_PLAYER_VOICES, XMP_MAX_CHANNELS );
	if( xmp_load_module_from_callbacks(Context,&Stream,Callbacks)<0
	|| xmp_start_player(Context,48000,0)<0 )
	{
		xmp_free_context( Context );
		return NULL;
	}
	return (void*)Context;
}

UBOOL WiiAudioMusicGetInfo( void* OpaqueContext, INT& Channels, INT& Orders, INT& HigherOrder, INT& LastOrder )
{
	if( !OpaqueContext )
		return 0;
	struct xmp_module_info Info;
	WiiAudioLock();
	xmp_get_module_info( (xmp_context)OpaqueContext, &Info );
	if( !Info.mod )
	{
		WiiAudioUnlock();
		return 0;
	}
	Channels = Info.mod->chn;
	Orders = Info.mod->len;
	HigherOrder = -1;
	LastOrder = -1;
	for( INT i=Info.mod->len-1; i>=0; --i )
		if( Info.mod->xxo[i] < Info.mod->pat )
		{
			LastOrder = i;
			break;
		}
	for( INT i=1; i<Info.mod->len; ++i )
		if( Info.mod->xxo[i] < Info.mod->pat )
		{
			HigherOrder = i;
			break;
		}
	WiiAudioUnlock();
	return LastOrder>=0;
}

UBOOL WiiAudioMusicPlay( void* OpaqueContext, INT Order )
{
	if( !OpaqueContext )
		return 0;
	xmp_context Context = (xmp_context)OpaqueContext;
	UBOOL Result = 0;
	WiiAudioLock();
	struct xmp_module_info Info;
	xmp_get_module_info( Context, &Info );
	if( Info.mod && Order>=0 && Order<Info.mod->len && Info.mod->xxo[Order]!=XMP_MARK_END
	&& (!WiiAudioMusicContext || WiiAudioMusicContext==Context) )
	{
		// A new player cuts the old notes and also restarts the order that plays now.
		WiiAudioMusicPlaying = 0;
		WiiAudioMusicFrameOffset = WiiAudioMusicFrameCount = 0;
		// Half level leaves headroom for loud songs, so that the limiter acts and not the player clamp.
		if( !xmp_start_player(Context,48000,0) && !xmp_set_player(Context,XMP_PLAYER_AMP,0) && (Order==0 || xmp_set_position(Context,Order)>=Order) )
		{
			WiiAudioMusicContext = Context;
			WiiAudioMusicOrder = Order;
			WiiAudioMusicPlaying = 1;
			Result = 1;
		}
	}
	WiiAudioUnlock();
	return Result;
}

void WiiAudioMusicStop( void* OpaqueContext )
{
	if( !OpaqueContext )
		return;
	WiiAudioLock();
	if( WiiAudioMusicContext==(xmp_context)OpaqueContext )
	{
		WiiAudioMusicPlaying = 0;
		WiiAudioMusicFrameOffset = WiiAudioMusicFrameCount = 0;
		WiiAudioMusicOrder = 255;
		WiiAudioMusicGain = WiiAudioMusicTargetGain = 0;
	}
	WiiAudioUnlock();
}

void WiiAudioMusicSetGain( INT Gain )
{
	WiiAudioLock();
	WiiAudioMusicTargetGain = Clamp( Gain, 0, WiiAudioUnityGain );
	WiiAudioUnlock();
}

void WiiAudioMusicUnload( void* OpaqueContext )
{
	if( !OpaqueContext )
		return;
	xmp_context Context = (xmp_context)OpaqueContext;
	WiiAudioLock();
	if( WiiAudioMusicContext==Context )
	{
		WiiAudioMusicContext = NULL;
		WiiAudioMusicPlaying = 0;
		WiiAudioMusicFrameOffset = WiiAudioMusicFrameCount = 0;
		WiiAudioMusicOrder = -1;
		WiiAudioMusicGain = WiiAudioMusicTargetGain = 0;
	}
	WiiAudioUnlock();
	xmp_free_context( Context );
}

#ifdef UT99WII_AUDIO_TEST
void WiiAudioResetStats()
{
	WiiAudioLock();
	memset( &WiiAudioStatistics, 0, sizeof(WiiAudioStatistics) );
	WiiAudioUnlock();
}

void WiiAudioGetStats( FWiiAudioStats& Stats )
{
	WiiAudioLock();
	Stats = WiiAudioStatistics;
	Stats.MusicOrder = WiiAudioMusicOrder;
	WiiAudioUnlock();
}
#endif
