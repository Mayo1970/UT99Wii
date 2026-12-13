#include "WiiAudio.h"
#include "WiiAdpcm.h"
#include <string.h>

extern ENGINE_API UMusic* GWiiMenuSong;
extern ENGINE_API UBOOL GWiiMenuSongHeld;

extern "C" void* WiiXmpMalloc( size_t Size )
{
	return appMalloc( (DWORD)(Size ? Size : 1), TEXT("libxmp") );
}

extern "C" void* WiiXmpCalloc( size_t Count, size_t Size )
{
	if( Count && Size > ((size_t)0xffffffffu)/Count )
		return NULL;
	size_t Total = Count*Size;
	void* Memory = WiiXmpMalloc( Total );
	if( Memory )
		memset( Memory, 0, Total ? Total : 1 );
	return Memory;
}

extern "C" void* WiiXmpRealloc( void* Memory, size_t Size )
{
	if( !Size )
	{
		if( Memory )
			appFree( Memory );
		return NULL;
	}
	if( !Memory )
		return WiiXmpMalloc( Size );
	return appRealloc( Memory, (DWORD)Size, TEXT("libxmp") );
}

extern "C" void WiiXmpFree( void* Memory )
{
	if( Memory )
		appFree( Memory );
}

extern "C" char* WiiXmpStrdup( const char* Text )
{
	if( !Text )
		return NULL;
	size_t Length = strlen( Text );
	size_t Bytes = Length+1;
	char* Copy = (char*)WiiXmpMalloc( Bytes );
	if( Copy )
		memcpy( Copy, Text, Bytes );
	return Copy;
}


IMPLEMENT_CLASS(UWiiAudioSubsystem);

static FWiiAudioSample* WiiAudioSamples = NULL;
static const void* WiiAudioRegistering = (const void*)-1;
static const void* WiiAudioBadSample = (const void*)-2;
static const void* WiiAudioBadMusic = (const void*)-3;

static INT WiiAudioMusicGain( BYTE Volume, FLOAT Fade )
{
	return Clamp<INT>( (INT)(Volume * Max(Fade,0.f) * (32768.f/255.f)), 0, 32768 );
}

static _WORD WiiAudioReadLE16( const BYTE* Data )
{
	return (_WORD)(Data[0] | ((_WORD)Data[1] << 8));
}

static DWORD WiiAudioReadLE32( const BYTE* Data )
{
	return (DWORD)Data[0] | ((DWORD)Data[1] << 8) | ((DWORD)Data[2] << 16) | ((DWORD)Data[3] << 24);
}

static UBOOL WiiAudioFindFormatTag( TArray<BYTE>& Data, _WORD& FormatTag )
{
	if( Data.Num() < 12 )
		return 0;
	BYTE* Bytes = &Data(0);
	if( appMemcmp(Bytes,"RIFF",4) || appMemcmp(Bytes+8,"WAVE",4) )
		return 0;
	DWORD Offset = 12;
	DWORD Total = Data.Num();
	while( Offset <= Total && Total - Offset >= 8 )
	{
		DWORD ChunkLength = WiiAudioReadLE32( Bytes + Offset + 4 );
		DWORD Available = Total - Offset - 8;
		if( !appMemcmp(Bytes+Offset,"fmt ",4) )
		{
			if( ChunkLength < 16 || ChunkLength > Available || Available < 16 )
				return 0;
			FormatTag = WiiAudioReadLE16( Bytes + Offset + 8 );
			return 1;
		}
		if( ChunkLength > Available )
			return 0;
		DWORD Advance = 8 + ((ChunkLength + 1) & ~1u);
		if( Advance > Total - Offset )
			break;
		Offset += Advance;
	}
	return 0;
}

static void WiiAudioLogBadSound( USound* Sound )
{
	debugf( NAME_DevSound, TEXT("Wii audio rejected sound %s"), Sound ? Sound->GetFullName() : TEXT("<null>") );
}

static void WiiAudioRemoveSample( FWiiAudioSample* Sample )
{
	FWiiAudioSample** Link = &WiiAudioSamples;
	while( *Link )
	{
		if( *Link == Sample )
		{
			*Link = Sample->Next;
			return;
		}
		Link = &(*Link)->Next;
	}
}

static void WiiAudioFreeAllSamples()
{
	FWiiAudioSample* Sample = WiiAudioSamples;
	WiiAudioSamples = NULL;
	while( Sample )
	{
		FWiiAudioSample* Next = Sample->Next;
		USound* Owner = (USound*)Sample->Owner;
		if( Owner && Owner->Handle == Sample )
			Owner->Handle = NULL;
		appFree( Sample );
		Sample = Next;
	}
}

UWiiAudioSubsystem::FPlayingSound::FPlayingSound()
:	Handle(0)
,	Actor(NULL)
,	Id(0)
,	Sound(NULL)
,	Location(0,0,0)
,	Volume(0.f)
,	Radius(0.f)
,	Pitch(0.f)
,	Priority(0.f)
,	Active(0)
{}

UWiiAudioSubsystem::FPlayingSound::FPlayingSound( AActor* InActor, INT InId, USound* InSound, FVector InLocation, FLOAT InVolume, FLOAT InRadius, FLOAT InPitch, FLOAT InPriority )
:	Handle(0)
,	Actor(InActor)
,	Id(InId)
,	Sound(InSound)
,	Location(InLocation)
,	Volume(InVolume)
,	Radius(InRadius)
,	Pitch(InPitch)
,	Priority(InPriority)
,	Active(1)
{}

UWiiAudioSubsystem::UWiiAudioSubsystem()
:	CurrentMusic(NULL)
,	CurrentSection(255)
,	MusicFade(1.f)
,	LastTime(appSeconds())
,	Viewport(NULL)
,	FreeSlot(0)
,	Initialized(0)
{}

void UWiiAudioSubsystem::StaticConstructor()
{
	guard(UWiiAudioSubsystem::StaticConstructor);
	new(GetClass(),TEXT("ReverseStereo"),RF_Public)UBoolProperty(CPP_PROPERTY(ReverseStereo),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("UseSurround"),RF_Public)UBoolProperty(CPP_PROPERTY(UseSurround),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("Use3dHardware"),RF_Public)UBoolProperty(CPP_PROPERTY(Use3dHardware),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("LowSoundQuality"),RF_Public)UBoolProperty(CPP_PROPERTY(LowSoundQuality),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("Channels"),RF_Public)UIntProperty(CPP_PROPERTY(Channels),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("SoundVolume"),RF_Public)UByteProperty(CPP_PROPERTY(SoundVolume),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("MusicVolume"),RF_Public)UByteProperty(CPP_PROPERTY(MusicVolume),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("AmbientFactor"),RF_Public)UFloatProperty(CPP_PROPERTY(AmbientFactor),TEXT("Audio"),CPF_Config);
	new(GetClass(),TEXT("DopplerSpeed"),RF_Public)UFloatProperty(CPP_PROPERTY(DopplerSpeed),TEXT("Audio"),CPF_Config);
	ReverseStereo = 0;
	UseSurround = 0;
	Use3dHardware = 0;
	LowSoundQuality = 0;
	Channels = 32;
	SoundVolume = 200;
	MusicVolume = 150;
	AmbientFactor = 0.7f;
	DopplerSpeed = 6500.f;
	unguard;
}

void UWiiAudioSubsystem::PostEditChange()
{
	guard(UWiiAudioSubsystem::PostEditChange);
	ClampConfig();
	for( INT i=Channels; i<WII_AUDIO_VOICES; ++i )
		StopSound( i );
	WiiAudioMusicSetGain( WiiAudioMusicGain(MusicVolume,MusicFade) );
	unguard;
}

void UWiiAudioSubsystem::ClampConfig()
{
	Channels = Clamp<INT>( Channels, 1, WII_AUDIO_VOICES );
	AmbientFactor = Clamp( AmbientFactor, 0.f, 10.f );
	DopplerSpeed = Clamp( DopplerSpeed, 1.f, 100000.f );
}

UBOOL UWiiAudioSubsystem::Init()
{
	guard(UWiiAudioSubsystem::Init);
	ClampConfig();
	Viewport = NULL;
	if( !WiiAudioMixerInit() )
		return 0;
	USound::Audio = this;
	UMusic::Audio = this;
	Initialized = 1;
	return 1;
	unguard;
}

// Voice packs and the announcer are about 3 MB a map and few of them play; a late taunt is not noticed.
static UBOOL WiiAudioRegisterOnPlay( USound* Sound )
{
	UObject* Top = Sound;
	while( Top->GetOuter() )
		Top = Top->GetOuter();
	const TCHAR* Name = Top->GetName();
	INT Length = appStrlen( Name );
	return appStricmp(Name,TEXT("Announcer"))==0 || (Length>=5 && appStricmp(Name+Length-5,TEXT("Voice"))==0);
}

void UWiiAudioSubsystem::SetViewport( UViewport* InViewport )
{
	guard(UWiiAudioSubsystem::SetViewport);
	for( INT i=0; i<Channels; ++i )
		StopSound( i );
	UBOOL ChangedViewport = Viewport != InViewport;
	if( ChangedViewport )
	{
		for( TObjectIterator<UMusic> It; It; ++It )
			if( It->Handle )
				UnregisterMusic( *It );
		CurrentMusic = NULL;
		CurrentSection = 255;
	}
	Viewport = InViewport;
	LastTime = appSeconds();
	if( !Viewport )
		return;
	if( ChangedViewport && Viewport->Actor && Viewport->Actor->Song
	&& Viewport->Actor->Transition==MTRAN_None )
		Viewport->Actor->Transition = MTRAN_Instant;
	// Reading a song from SD on its first update stalls the first frame of a map by about 500 ms.
	UMusic* Song = Viewport->Actor ? Viewport->Actor->Song : NULL;
	if( Song && !Song->Handle )
	{
		if( CurrentMusic && CurrentMusic!=Song )
			UnregisterMusic( CurrentMusic );
		LoadMusic( Song );
	}
	for( TObjectIterator<USound> It; It; ++It )
		if( It->Handle != WiiAudioRegistering && !WiiAudioRegisterOnPlay(*It) )
			RegisterSound( *It );
	unguard;
}

void UWiiAudioSubsystem::LoadMusic( UMusic* Music )
{
	guard(UWiiAudioSubsystem::LoadMusic);
	void* Context = NULL;
	FArchive* Ar = Music->Data.GetSavedAr();
	if( !Music->Data.Num() && Ar && Music->Data.GetSavedPos()>0 && (Music!=GWiiMenuSong || !GWiiMenuSongHeld) )
	{
		// Same layout TLazyArray::Load reads: count, then the bytes.
		INT PushedPos = Ar->Tell();
		Ar->Seek( Music->Data.GetSavedPos() );
		INT Count = 0;
		*Ar << AR_INDEX(Count);
		Context = WiiAudioMusicLoadStream( *Ar, Count );
		Ar->Seek( PushedPos );
	}
	else
	{
		Music->Data.Load();
		Context = Music->Data.Num() ? WiiAudioMusicLoad( &Music->Data(0), Music->Data.Num() ) : NULL;
	}
	// Entry holds the menu song in RAM: re-reading it from SD stalls the menu by 350 ms.
	if( Music!=GWiiMenuSong || !GWiiMenuSongHeld )
		Music->Data.Unload();
	Music->Handle = Context ? Context : (void*)WiiAudioBadMusic;
	if( !Context )
		debugf( NAME_DevMusic, TEXT("Wii audio cannot load %s"), Music->GetFullName() );
	unguard;
}

UViewport* UWiiAudioSubsystem::GetViewport()
{
	guard(UWiiAudioSubsystem::GetViewport);
	return Viewport;
	unguard;
}

UBOOL UWiiAudioSubsystem::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UWiiAudioSubsystem::Exec);
	const TCHAR* Str = Cmd;
	if( ParseCommand(&Str,TEXT("MUSICORDER")) )
	{
		INT Order = appAtoi( Str );
		if( CurrentMusic && CurrentMusic->Handle && CurrentMusic->Handle!=WiiAudioBadMusic )
		{
			if( WiiAudioMusicPlay(CurrentMusic->Handle,Order) )
				CurrentSection = (BYTE)Min(Order,254);
			else
				Ar.Logf( TEXT("MUSICORDER %d is outside the module order list"), Order );
		}
		return 1;
	}
	return 0;
	unguard;
}

void UWiiAudioSubsystem::RegisterMusic( UMusic* Music )
{
	guard(UWiiAudioSubsystem::RegisterMusic);
	(void)Music;
	unguard;
}

void UWiiAudioSubsystem::UnregisterMusic( UMusic* Music )
{
	guard(UWiiAudioSubsystem::UnregisterMusic);
	if( Music )
	{
		if( Music->Handle && Music->Handle!=WiiAudioBadMusic )
			WiiAudioMusicUnload( Music->Handle );
		Music->Handle = NULL;
		if( CurrentMusic==Music )
		{
			CurrentMusic = NULL;
			CurrentSection = 255;
			WiiAudioMusicSetGain( 0 );
		}
	}
	unguard;
}

void UWiiAudioSubsystem::RegisterSound( USound* Sound )
{
	guard(UWiiAudioSubsystem::RegisterSound);
	if( !Sound || Sound->Handle )
		return;
	Sound->Handle = (void*)WiiAudioRegistering;
	Sound->Data.Load();
	FWiiAudioSample* Sample = NULL;
	if( Sound->Data.Num() > 0 )
	{
		FWaveModInfo WaveInfo;
		_WORD FormatTag = 0;
		if( WaveInfo.ReadWaveInfo(Sound->Data) && WiiAudioFindFormatTag(Sound->Data,FormatTag) && FormatTag == 1 )
		{
			DWORD Channels = WiiAudioReadLE16((BYTE*)WaveInfo.pChannels);
			DWORD Bits = WiiAudioReadLE16((BYTE*)WaveInfo.pBitsPerSample);
			DWORD Rate = WiiAudioReadLE32((BYTE*)WaveInfo.pSamplesPerSec);
			DWORD BlockAlign = WiiAudioReadLE16((BYTE*)WaveInfo.pBlockAlign);
			BYTE* Base = &Sound->Data(0);
			DWORD TotalBytes = Sound->Data.Num();
			DWORD DataOffset = WaveInfo.SampleDataStart >= Base && WaveInfo.SampleDataStart <= Base + TotalBytes
				? (DWORD)(WaveInfo.SampleDataStart - Base) : TotalBytes;
			DWORD DataBytes = DataOffset <= TotalBytes ? Min<DWORD>(WaveInfo.SampleDataSize,TotalBytes-DataOffset) : 0;
			DWORD BytesPerSample = Bits / 8;
			DWORD ExpectedAlign = Channels * BytesPerSample;
			if( (Channels == 1 || Channels == 2) && (Bits == 8 || Bits == 16) && Rate > 0
			&& BlockAlign == ExpectedAlign && DataBytes >= ExpectedAlign )
			{
				DWORD Frames = DataBytes / ExpectedAlign;
				DWORD PcmBytes = Frames * ExpectedAlign;
				DWORD PcmOffset = (sizeof(FWiiAudioSample) + 31) & ~31u;
				// Mono sounds are kept as 4-bit ADPCM: a quarter of 16-bit PCM, so maps with many bots keep free memory.
				UBOOL Adpcm = Channels == 1;
				DWORD StoreBytes = Adpcm ? WiiAdpcmBytes(Frames) : PcmBytes;
				if( Frames && Frames < 0x10000000u && StoreBytes <= 0xffffffffu - PcmOffset )
				{
					Sample = (FWiiAudioSample*)appMalloc( PcmOffset + StoreBytes, TEXT("Wii audio sample") );
					if( Sample )
					{
						Sample->Data = (BYTE*)Sample + PcmOffset;
						Sample->Frames = Frames;
						Sample->SampleRate = Rate;
						Sample->Channels = (BYTE)Channels;
						Sample->BitsPerSample = (BYTE)(Adpcm ? 4 : Bits);
						Sample->Loop = 0;
						Sample->LoopStart = 0;
						Sample->LoopEnd = Frames;
						Sample->Owner = Sound;
						Sample->Next = NULL;
						Sound->Duration = (FLOAT)Frames / (FLOAT)Rate;
						BYTE* Source = WaveInfo.SampleDataStart;
						BYTE* Destination = (BYTE*)Sample->Data;
						if( Adpcm )
							WiiAdpcmEncode( Source, Bits, Frames, Destination );
						else if( Bits == 8 )
						{
							for( DWORD i=0; i<PcmBytes; ++i )
								Destination[i] = (BYTE)((INT)Source[i] - 128);
						}
						else
						{
							for( DWORD i=0; i<PcmBytes; i+=2 )
							{
								_WORD Value = WiiAudioReadLE16( Source+i );
								Destination[i] = (BYTE)(Value >> 8);
								Destination[i+1] = (BYTE)Value;
							}
						}
						if( WaveInfo.SampleLoopsNum > 0 && WaveInfo.pSampleLoop )
						{
							BYTE* Loop = (BYTE*)WaveInfo.pSampleLoop;
							DWORD Start = WiiAudioReadLE32( Loop + STRUCT_OFFSET(FSampleLoop,dwStart) );
							DWORD InclusiveEnd = WiiAudioReadLE32( Loop + STRUCT_OFFSET(FSampleLoop,dwEnd) );
							if( Start < Frames && InclusiveEnd >= Start && InclusiveEnd < Frames )
							{
								Sample->Loop = 1;
								Sample->LoopStart = Start;
								Sample->LoopEnd = InclusiveEnd + 1;
							}
						}
						Sample->Next = WiiAudioSamples;
						WiiAudioSamples = Sample;
					}
				}
			}
		}
	}
	if( Sample )
		Sound->Handle = Sample;
	else
	{
		Sound->Handle = (void*)WiiAudioBadSample;
		WiiAudioLogBadSound( Sound );
	}
	Sound->Data.Unload();
	unguard;
}

void UWiiAudioSubsystem::UnregisterSound( USound* Sound )
{
	guard(UWiiAudioSubsystem::UnregisterSound);
	if( !Sound )
		return;
	// A slot can hold a sound that is not registered yet.
	for( INT i=0; i<Channels; ++i )
		if( PlayingSounds[i].Sound == Sound )
			StopSound( i );
	if( Sound->Handle == WiiAudioRegistering || Sound->Handle == WiiAudioBadSample )
	{
		Sound->Handle = NULL;
		return;
	}
	FWiiAudioSample* Sample = (FWiiAudioSample*)Sound->Handle;
	if( Sample )
	{
		WiiAudioStopSample( Sample );
		WiiAudioRemoveSample( Sample );
		Sound->Handle = NULL;
		appFree( Sample );
	}
	else
		Sound->Handle = NULL;
	unguard;
}

FLOAT UWiiAudioSubsystem::SoundPriority( FVector Location, FLOAT Volume, FLOAT Radius ) const
{
	AActor* ViewActor = Viewport && Viewport->Actor
		? (Viewport->Actor->ViewTarget ? Viewport->Actor->ViewTarget : Viewport->Actor) : NULL;
	if( !ViewActor )
		return Volume;
	FLOAT Distance = (Location-ViewActor->Location).Size();
	if( Radius > 0.f )
		return Volume * (1.f - Distance/Radius);
	return Distance <= 0.f ? Volume : -1000000.f;
}

UBOOL UWiiAudioSubsystem::PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch )
{
	guard(UWiiAudioSubsystem::PlaySound);
	if( !Viewport || !Sound )
		return 0;
	if( (Id&14) == 2*SLOT_None )
		Id = 16 * --FreeSlot;
	FLOAT Priority = SoundPriority( Location, Volume, Radius );
	INT Index = -1;
	FLOAT BestPriority = Priority;
	for( INT i=0; i<Channels; ++i )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( Playing.Active && (Playing.Id&~1)==(Id&~1) )
		{
			if( Id&1 )
				return 0;
			Index = i;
			break;
		}
		if( !Playing.Active || Playing.Priority <= BestPriority )
		{
			Index = i;
			BestPriority = Playing.Active ? Playing.Priority : -1000000.f;
		}
	}
	if( Index == -1 )
		return 0;
	StopSound( Index );
	if( Sound != (USound*)-1 )
		PlayingSounds[Index] = FPlayingSound( Actor, Id, Sound, Location, Volume, Radius, Pitch, Priority );
	return 1;
	unguard;
}

void UWiiAudioSubsystem::StopSound( INT Index )
{
	if( PlayingSounds[Index].Handle )
		WiiAudioStop( PlayingSounds[Index].Handle );
	PlayingSounds[Index] = FPlayingSound();
}

void UWiiAudioSubsystem::NoteDestroy( AActor* Actor )
{
	guard(UWiiAudioSubsystem::NoteDestroy);
	if( !Actor )
		return;
	for( INT i=0; i<Channels; ++i )
	{
		if( PlayingSounds[i].Active && PlayingSounds[i].Actor == Actor )
		{
			if( (PlayingSounds[i].Id&14) == SLOT_Ambient*2 )
				StopSound( i );
			else
				PlayingSounds[i].Actor = NULL;
		}
	}
	unguard;
}

void UWiiAudioSubsystem::Update( FPointRegion Region, FCoords& Coords )
{
	guard(UWiiAudioSubsystem::Update);
	(void)Region;
	if( !Viewport || !Viewport->Actor )
		return;
	DOUBLE Now = appSeconds();
	DOUBLE DeltaTime = Clamp<DOUBLE>( Now-LastTime, 0.0, 1.0 );
	LastTime = Now;
	AActor* ViewActor = Viewport->Actor->ViewTarget ? Viewport->Actor->ViewTarget : Viewport->Actor;
	ULevel* Level = Viewport->Actor->GetLevel();
	UBOOL Realtime = Viewport->IsRealtime() && Level && Level->GetLevelInfo()->Pauser==TEXT("");
	if( Realtime )
	{
		for( INT i=0; i<Level->Actors.Num(); ++i )
		{
			AActor* Actor = Level->Actors(i);
			if( !Actor || Actor->bDeleteMe || !Actor->AmbientSound )
				continue;
			FLOAT Radius = Actor->WorldSoundRadius();
			if( FDistSquared(ViewActor->Location,Actor->Location) > Square(Radius) )
				continue;
			INT Id = Actor->GetIndex()*16 + SLOT_Ambient*2;
			UBOOL AlreadyPlaying = 0;
			for( INT j=0; j<Channels; ++j )
				if( PlayingSounds[j].Active && PlayingSounds[j].Id == Id )
					AlreadyPlaying = 1;
			if( !AlreadyPlaying )
				PlaySound( Actor, Id, Actor->AmbientSound, Actor->Location, AmbientFactor*Actor->SoundVolume/255.f, Radius, Actor->SoundPitch/64.f );
		}
	}
	for( INT i=0; i<Channels; ++i )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( !Playing.Active || (Playing.Id&14) != SLOT_Ambient*2 )
			continue;
		AActor* AmbientActor = Playing.Actor;
		if( !Realtime || !AmbientActor || AmbientActor->bDeleteMe
		|| FDistSquared(ViewActor->Location,AmbientActor->Location) > Square(AmbientActor->WorldSoundRadius())
		|| AmbientActor->AmbientSound != Playing.Sound )
		{
			StopSound( i );
			continue;
		}
		FLOAT Brightness = 2.f * (AmbientFactor*AmbientActor->SoundVolume/255.f);
		if( AmbientActor->LightType != LT_None )
			Brightness *= AmbientActor->LightBrightness/255.f;
		Playing.Volume = Brightness;
		Playing.Radius = AmbientActor->WorldSoundRadius();
		Playing.Pitch = AmbientActor->SoundPitch/64.f;
	}
	for( INT i=0; i<Channels; ++i )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( !Playing.Active )
			continue;
		if( Playing.Actor && !Playing.Actor->IsValid() )
			Playing.Actor = NULL;
		if( Playing.Handle && WiiAudioFinished(Playing.Handle) )
		{
			Playing = FPlayingSound();
			continue;
		}
		if( Playing.Actor )
			Playing.Location = Playing.Actor->Location;
		Playing.Priority = SoundPriority( Playing.Location, Playing.Volume, Playing.Radius );
		FVector Location = Playing.Location.TransformPointBy( Coords );
		FLOAT PanAngle = appAtan2( Location.X, Abs(Location.Z) );
		FLOAT Size = Location.Size();
		FLOAT CenterDist = 0.1f * Playing.Radius;
		if( Playing.Radius > 0.f && Location.SizeSquared() < Square(CenterDist) )
			PanAngle *= Size / CenterDist;
		FLOAT Pan = Clamp( 0.5f + PanAngle * 7.f / (8.f * (FLOAT)PI), 0.f, 1.f );
		FLOAT Attenuation = Playing.Radius > 0.f ? Clamp(1.f-Size/Playing.Radius,0.f,1.f) : (Size <= 0.f ? 1.f : 0.f);
		FLOAT Volume = Clamp( Playing.Volume * Attenuation, 0.f, 1.f ) * SoundVolume / 255.f;
		FLOAT PanFactor = (Pan-0.5f)*2.f;
		FLOAT Left = Clamp( 1.f-PanFactor, 0.f, 1.f );
		FLOAT Right = Clamp( 1.f+PanFactor, 0.f, 1.f );
		if( (ReverseStereo & FIRST_BITFIELD) != 0 )
		{
			FLOAT Temp = Left;
			Left = Right;
			Right = Temp;
		}
		if( Location.Z < 0.f && (UseSurround & FIRST_BITFIELD) != 0 )
			Right = -Right;
		FLOAT Doppler = 1.f;
		if( Playing.Actor && DopplerSpeed > 0.f )
		{
			FLOAT V = (Playing.Actor->Velocity | (Playing.Actor->Location-ViewActor->Location).SafeNormal());
			Doppler = Clamp( 1.f-V/DopplerSpeed, 0.5f, 2.f );
		}
		FWiiAudioSample* Sample = (FWiiAudioSample*)Playing.Sound->Handle;
		if( !Sample )
			RegisterSound( Playing.Sound );
		Sample = (FWiiAudioSample*)Playing.Sound->Handle;
		if( Sample == (FWiiAudioSample*)WiiAudioBadSample )
		{
			Playing = FPlayingSound();
			continue;
		}
		if( !Sample || Sample == (FWiiAudioSample*)WiiAudioRegistering )
			continue;
		FLOAT StepFloat = Sample->SampleRate * Playing.Pitch * Doppler * (65536.f/48000.f);
		DWORD Step = StepFloat <= 1.f ? 1 : StepFloat >= 4294967040.f ? 0xffffffffu : (DWORD)StepFloat;
		INT GainLeft = (INT)(Volume * Left * 32767.f);
		INT GainRight = (INT)(Volume * Right * 32767.f);
		if( Playing.Handle )
			WiiAudioUpdate( Playing.Handle, Step, GainLeft, GainRight );
		else
			Playing.Handle = WiiAudioStart( Sample, Step, GainLeft, GainRight );
	}
	APlayerPawn* Player = Viewport->Actor;
	if( Player->Transition!=MTRAN_None )
	{
		UBOOL ChangeMusic = CurrentMusic!=Player->Song;
		if( CurrentMusic )
		{
			FLOAT Rate = Player->Transition==MTRAN_Fade ? 1.f : Player->Transition==MTRAN_SlowFade ? 0.2f
				: Player->Transition==MTRAN_FastFade ? 3.f : 0.f;
			UBOOL Ready = CurrentSection==255 || Rate==0.f;
			if( !Ready )
			{
				MusicFade -= (FLOAT)DeltaTime*Rate;
				Ready = MusicFade < -Rate*0.08f;
			}
			if( Ready )
			{
				if( ChangeMusic )
					UnregisterMusic( CurrentMusic );
				CurrentMusic = NULL;
			}
		}
		if( !CurrentMusic )
		{
			MusicFade = 1.f;
			CurrentMusic = Player->Song;
			CurrentSection = Player->SongSection;
			if( CurrentMusic && !CurrentMusic->Handle )
				LoadMusic( CurrentMusic );
			if( CurrentMusic && CurrentMusic->Handle!=WiiAudioBadMusic )
			{
				if( CurrentSection==255 )
					WiiAudioMusicStop( CurrentMusic->Handle );
				else if( !WiiAudioMusicPlay(CurrentMusic->Handle,CurrentSection) )
					debugf( NAME_DevMusic, TEXT("Wii audio: no order %d in %s"), CurrentSection, CurrentMusic->GetFullName() );
			}
			Player->Transition = MTRAN_None;
		}
	}
	WiiAudioMusicSetGain( CurrentMusic && CurrentSection!=255
		? WiiAudioMusicGain(MusicVolume,MusicFade) : 0 );
	unguard;
}

UBOOL UWiiAudioSubsystem::GetLowQualitySetting()
{
	guard(UWiiAudioSubsystem::GetLowQualitySetting);
	return (LowSoundQuality & FIRST_BITFIELD) != 0;
	unguard;
}

void UWiiAudioSubsystem::RenderAudioGeometry( FSceneNode* Frame )
{
	guard(UWiiAudioSubsystem::RenderAudioGeometry);
	unguard;
}

void UWiiAudioSubsystem::PostRender( FSceneNode* Frame )
{
	guard(UWiiAudioSubsystem::PostRender);
	unguard;
}

void UWiiAudioSubsystem::Destroy()
{
	guard(UWiiAudioSubsystem::Destroy);
	if( USound::Audio == this )
		USound::Audio = NULL;
	if( UMusic::Audio == this )
		UMusic::Audio = NULL;
	Viewport = NULL;
	WiiAudioMixerShutdown();
	for( TObjectIterator<UMusic> It; It; ++It )
		if( It->Handle )
			UnregisterMusic( *It );
	CurrentMusic = NULL;
	WiiAudioFreeAllSamples();
	Initialized = 0;
	Super::Destroy();
	unguard;
}

void UWiiAudioSubsystem::ShutdownAfterError()
{
	guard(UWiiAudioSubsystem::ShutdownAfterError);
	if( USound::Audio == this )
		USound::Audio = NULL;
	if( UMusic::Audio == this )
		UMusic::Audio = NULL;
	Viewport = NULL;
	WiiAudioStopDMA();
	Initialized = 0;
	Super::ShutdownAfterError();
	unguard;
}
