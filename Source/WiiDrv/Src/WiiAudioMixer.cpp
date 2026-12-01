#include "WiiAudio.h"

#include <asndlib.h>
#include <ogc/cache.h>
#include <ogc/lwp.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/mutex.h>
#include <ogc/semaphore.h>
#include <string.h>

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

static void WiiAudioMixRun( FWiiMixerVoice& Voice, INT* Out, INT Count, INT RampLeft, INT RampRight )
{
	if( Voice.Sample->BitsPerSample==8 )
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

static void WiiAudioMixBlock( SWORD* Output )
{
#ifdef UT99WII_AUDIO_TEST
	u64 StartTime = gettime();
#endif
	memset( WiiAudioAccumulator, 0, sizeof(WiiAudioAccumulator) );
	for( INT i=0; i<WII_AUDIO_VOICES; ++i )
		if( WiiAudioVoices[i].Active )
			WiiAudioMixVoice( WiiAudioVoices[i] );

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
	WiiAudioUnlock();
}
#endif
