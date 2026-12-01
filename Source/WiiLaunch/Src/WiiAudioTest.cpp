#include "Core.h"
#include "Engine.h"
#include "FMallocWii.h"
#include "WiiAudio.h"

#include <stdio.h>
#include <math.h>
#include <string.h>

enum EWiiAudioTestStage
{
	AUDIO_TEST_START,
	AUDIO_TEST_REAL_CLEAR,
	AUDIO_TEST_REAL_PLAY,
	AUDIO_TEST_SLOT_REPLACE,
	AUDIO_TEST_SLOT_STOP_WAIT,
	AUDIO_TEST_PITCH1_CLEAR,
	AUDIO_TEST_PITCH1_WAIT,
	AUDIO_TEST_PITCH2_CLEAR,
	AUDIO_TEST_PITCH2_WAIT,
	AUDIO_TEST_LOOP_CLEAR,
	AUDIO_TEST_LOOP_WAIT,
	AUDIO_TEST_NOLOOP_CLEAR,
	AUDIO_TEST_NOLOOP_WAIT,
	AUDIO_TEST_STALE_CLEAR,
	AUDIO_TEST_STALE_WAIT_OLD,
	AUDIO_TEST_STALE_WAIT_NEW,
	AUDIO_TEST_VOLUME_CLEAR,
	AUDIO_TEST_VOLUME_ZERO_WAIT,
	AUDIO_TEST_VOLUME_RESTORED_WAIT,
	AUDIO_TEST_AMBIENT_CLEAR,
	AUDIO_TEST_AMBIENT_START_WAIT,
	AUDIO_TEST_AMBIENT_OUT_WAIT,
	AUDIO_TEST_AMBIENT_PAUSE_WAIT,
	AUDIO_TEST_AMBIENT_PAUSE_STOP_WAIT,
	AUDIO_TEST_AMBIENT_NOTE_DESTROY_WAIT,
	AUDIO_TEST_AMBIENT_NOTE_DESTROY_CLEAR,
	AUDIO_TEST_ANNOUNCER_CLEAR,
	AUDIO_TEST_ANNOUNCER_WAIT,
	AUDIO_TEST_LEVEL_WAIT,
	AUDIO_TEST_LEVEL_SOAK,
	AUDIO_TEST_MUSIC_START,
	AUDIO_TEST_MUSIC_PLAY_WAIT,
	AUDIO_TEST_MUSIC_SECTION_WAIT,
	AUDIO_TEST_MUSIC_STOP_WAIT,
	AUDIO_TEST_MUSIC_RESTART_WAIT,
	AUDIO_TEST_MUSIC_FADE_EARLY,
	AUDIO_TEST_MUSIC_FADE_LATE,
	AUDIO_TEST_MUSIC_FADE_WAIT,
	AUDIO_TEST_MUSIC_FAST_WAIT,
	AUDIO_TEST_MUSIC_LOOP_WAIT,
	AUDIO_TEST_MUSIC_ORDER_WAIT,
	AUDIO_TEST_MUSIC_VOLUME_ZERO_WAIT,
	AUDIO_TEST_MUSIC_VOLUME_SILENT_WAIT,
	AUDIO_TEST_MUSIC_VOLUME_RESTORED_WAIT,
	AUDIO_TEST_MUSIC_BAD_ORDER_WAIT,
	AUDIO_TEST_MUSIC_BAD_MODULE_WAIT,
	AUDIO_TEST_MUSIC_ALL_START,
	AUDIO_TEST_MUSIC_ALL_WAIT,
	AUDIO_TEST_MUSIC_LEVEL_SOAK,
	AUDIO_TEST_MUSIC_LOAD_MIX_WAIT,
	AUDIO_TEST_MUSIC_FINAL_MIX_WAIT,
	AUDIO_TEST_DONE
};

struct FWiiAudioPanCase
{
	const char* Name;
	FLOAT X;
	FLOAT Z;
	FLOAT Radius;
	INT Kind;
};

struct FWiiAudioSavedAmbient
{
	AActor* Actor;
	USound* Sound;
};

static const INT WiiAudioAmbientSaveLimit = 1024;
static UEngine* WiiAudioTestEngine = NULL;
static UWiiAudioSubsystem* WiiAudioTestAudio = NULL;
static UViewport* WiiAudioTestViewport = NULL;
static APlayerPawn* WiiAudioTestPlayer = NULL;
static ULevel* WiiAudioTestLevel = NULL;
static USound* WiiAudioTestSound = NULL;
static USound* WiiAudioTestOtherSound = NULL;
static USound* WiiAudioTestAnnouncer = NULL;
static USound* WiiAudioTestLoopSound = NULL;
static AActor* WiiAudioTestAmbient = NULL;
static USound* WiiAudioTestAmbientSound = NULL;
static FString WiiAudioOriginalPauser;
static FVector WiiAudioOriginalPlayerLocation;
static AActor* WiiAudioOriginalViewTarget = NULL;
static FWiiAudioSavedAmbient WiiAudioSavedAmbients[WiiAudioAmbientSaveLimit];
static INT WiiAudioSavedAmbientCount = 0;
static SWORD WiiAudioTestPcm[48000] __attribute__((aligned(32)));
static FWiiAudioSample WiiAudioTestSample;
static FWiiAudioSample* WiiAudioTestLoopAsset = NULL;
static FWiiAudioHandle WiiAudioTestHandle = 0;
static FWiiAudioHandle WiiAudioOldHandle = 0;
static FWiiAudioHandle WiiAudioNewHandle = 0;
static EWiiAudioTestStage WiiAudioTestStage = AUDIO_TEST_START;
static DOUBLE WiiAudioTestStageTime = 0.0;
static DOUBLE WiiAudioFirstPitchTime = 0.0;
static DOUBLE WiiAudioSecondPitchTime = 0.0;
static DOUBLE WiiAudioTravelTime = 0.0;
static DOUBLE WiiAudioTravelMapTime = 0.0;
static INT WiiAudioTestFailures = 0;
static DOUBLE WiiAudioResetTime = 0.0;
static INT WiiAudioTestRealCase = 0;
static INT WiiAudioTestSlotId = 0;
static INT WiiAudioOriginalVolume = 200;
static INT WiiAudioOriginalMusicVolume = 150;
static UBOOL WiiAudioLevelChanged = 0;
static QWORD WiiAudioDistanceNearEnergy = 0;
static UMusic* WiiAudioTestMusic[64];
static INT WiiAudioTestMusicCount = 0;
static INT WiiAudioTestMusicFileCount = 0;
static INT WiiAudioTestMusicIndex = 0;
static UMusic* WiiAudioTestOtherMusic = NULL;
static INT WiiAudioTestMusicOrders = 0;
static INT WiiAudioTestOtherOrders = 0;
static INT WiiAudioTestMusicHigherOrder = -1;
static INT WiiAudioTestMusicLastOrder = -1;
static INT WiiAudioTestMusicChannels = 0;
static UMusic* WiiAudioTestOldMusic = NULL;
static UMusic* WiiAudioTestNewMusic = NULL;
static QWORD WiiAudioTestFadeEarlyEnergy = 0;
static QWORD WiiAudioTestFadeLateEnergy = 0;
static DOUBLE WiiAudioTestMusicFadeStart = 0.0;
static DWORD WiiAudioTestMusicMem1Before = 0;
static DWORD WiiAudioTestMusicMem2Before = 0;

static const FWiiAudioPanCase WiiAudioPanCases[] =
{
	{ "pan_left", -6000.f, 6500.f, 15000.f, 1 },
	{ "pan_right", 6000.f, 6500.f, 15000.f, 2 },
	{ "pan_centre", 0.f, 6500.f, 15000.f, 3 },
	{ "pan_behind", 0.f, -6500.f, 15000.f, 3 },
	{ "distance_near", 0.f, 100.f, 10000.f, 4 },
	{ "distance_half", 0.f, 5000.f, 10000.f, 5 },
	{ "distance_out", 0.f, 12000.f, 10000.f, 6 },
	{ "radius_zero_safe", 0.f, 0.f, 0.f, 7 }
};

static void WiiAudioTestReport( const char* Name, UBOOL Passed, QWORD Left=0, QWORD Right=0 )
{
	if( Passed )
		printf( "UTW_AUDIO ok %s\n", Name );
	else
	{
		++WiiAudioTestFailures;
		printf( "UTW_AUDIO FAIL %s %llu %llu\n", Name, (unsigned long long)Left, (unsigned long long)Right );
	}
}

static FWiiAudioSample* WiiAudioTestSoundSample( USound* Sound )
{
	if( !Sound || !Sound->Handle || Sound->Handle==(void*)-1 || Sound->Handle==(void*)-2 )
		return NULL;
	return (FWiiAudioSample*)Sound->Handle;
}

static UBOOL WiiAudioTestOuterIsAnnouncer( UObject* Object )
{
	while( Object && Object->GetOuter() )
		Object = Object->GetOuter();
	return Object && appStricmp(Object->GetName(),TEXT("Announcer"))==0;
}

static void WiiAudioTestFindSounds()
{
	// A level load frees the sounds of the last search.
	WiiAudioTestSound = WiiAudioTestOtherSound = WiiAudioTestAnnouncer = WiiAudioTestLoopSound = NULL;
	DWORD BestFrames = 0;
	for( TObjectIterator<USound> It; It; ++It )
	{
		FWiiAudioSample* Sample = WiiAudioTestSoundSample( *It );
		if( !Sample || Sample->SampleRate==0 )
			continue;
		if( WiiAudioTestOuterIsAnnouncer(*It) && !WiiAudioTestAnnouncer )
			WiiAudioTestAnnouncer = *It;
		if( Sample->Loop && !WiiAudioTestLoopSound )
		{
			WiiAudioTestLoopSound = *It;
			WiiAudioTestLoopAsset = Sample;
		}
		if( Sample->Channels==1 && Sample->Frames>BestFrames )
		{
			BestFrames = Sample->Frames;
			WiiAudioTestSound = *It;
		}
		else if( !WiiAudioTestSound && Sample->Frames>BestFrames )
		{
			BestFrames = Sample->Frames;
			WiiAudioTestSound = *It;
		}
		else if( WiiAudioTestSound && *It!=WiiAudioTestSound && !WiiAudioTestOtherSound )
			WiiAudioTestOtherSound = *It;
	}
}

static FCoords WiiAudioTestViewCoords()
{
	return GMath.ViewCoords / WiiAudioTestPlayer->ViewRotation / WiiAudioTestPlayer->Location;
}

static FVector WiiAudioTestWorldPosition( FLOAT LocalX, FLOAT LocalZ )
{
	FCoords View = WiiAudioTestViewCoords();
	return View.Origin + View.XAxis*LocalX + View.ZAxis*LocalZ;
}

static void WiiAudioTestBeginRealCase()
{
	WiiAudioStopAll();
	WiiAudioTestStage = AUDIO_TEST_REAL_CLEAR;
	WiiAudioTestStageTime = appSeconds();
}

static void WiiAudioTestUpdateAudio();

static void WiiAudioTestRunSlotCases()
{
	WiiAudioTestSlotId = WiiAudioTestPlayer->GetIndex()*16 + SLOT_Interface*2;
	FVector Location = WiiAudioTestPlayer->Location;
	WiiAudioResetStats();
	UBOOL Started = WiiAudioTestAudio->PlaySound(WiiAudioTestPlayer,WiiAudioTestSlotId,WiiAudioTestSound,Location,1.f,1600.f,1.f);
	WiiAudioTestUpdateAudio();
	WiiAudioTestReport( "slot_start", Started );
	WiiAudioTestStage = AUDIO_TEST_SLOT_REPLACE;
	WiiAudioTestStageTime = appSeconds();
}

static void WiiAudioTestUpdateAudio()
{
	FCoords Coordinates = WiiAudioTestViewCoords();
	WiiAudioTestAudio->Update( FPointRegion(), Coordinates );
}

static void WiiAudioTestSetSoundVolume( INT Volume )
{
	TCHAR Command[128];
	appSprintf( Command, TEXT("SET ini:Engine.Engine.AudioDevice SoundVolume %d"), Volume );
	WiiAudioTestEngine->Exec( Command, *GLog );
}

static void WiiAudioTestSetMusicVolume( INT Volume )
{
	TCHAR Command[128];
	appSprintf( Command, TEXT("SET ini:Engine.Engine.AudioDevice MusicVolume %d"), Volume );
	WiiAudioTestEngine->Exec( Command, *GLog );
}

static UBOOL WiiAudioTestClientSetMusic( UMusic* Music, BYTE Section, BYTE Transition )
{
	struct FClientSetMusicParms
	{
		UMusic* NewSong;
		BYTE NewSection;
		BYTE NewCdTrack;
		BYTE NewTransition;
	} Params;
	UFunction* Function = WiiAudioTestPlayer->FindFunction( FName(TEXT("ClientSetMusic")) );
	if( !Function )
		return 0;
	Params.NewSong = Music;
	Params.NewSection = Section;
	Params.NewCdTrack = 255;
	Params.NewTransition = Transition;
	WiiAudioTestPlayer->ProcessEvent( Function, &Params );
	WiiAudioTestUpdateAudio();
	return 1;
}

static UBOOL WiiAudioTestInPackage( UObject* Object, UObject* Package )
{
	while( Object && Object->GetOuter() )
	{
		if( Object->GetOuter()==Package )
			return 1;
		Object = Object->GetOuter();
	}
	return 0;
}

static void WiiAudioTestLoadMusicPackages()
{
	TArray<FString> Files = GFileManager->FindFiles( TEXT("../Music/*.umx"), 1, 0 );
	WiiAudioTestMusicFileCount = Files.Num();
	WiiAudioTestMusicCount = 0;
	for( INT i=0; i<Files.Num() && WiiAudioTestMusicCount<ARRAY_COUNT(WiiAudioTestMusic); ++i )
	{
		FString Filename = FString(TEXT("../Music/")) + Files(i);
		UPackage* Package = (UPackage*)UObject::LoadPackage( NULL, *Filename, LOAD_NoWarn );
		if( !Package )
		{
			printf( "UTW_AUDIO music_package_failed %s\n", *Filename );
			continue;
		}
		for( TObjectIterator<UMusic> It; It; ++It )
		{
			if( !WiiAudioTestInPackage(*It,Package) )
				continue;
			UBOOL Duplicate = 0;
			for( INT j=0; j<WiiAudioTestMusicCount; ++j )
				if( WiiAudioTestMusic[j]==*It )
					Duplicate = 1;
			if( !Duplicate )
				WiiAudioTestMusic[WiiAudioTestMusicCount++] = *It;
		}
	}
	WiiAudioTestOtherMusic = WiiAudioTestMusicCount>1 ? WiiAudioTestMusic[1] : NULL;
}

static void* WiiAudioTestLoadMusicContext( UMusic* Music )
{
	if( !Music )
		return NULL;
	Music->Data.Load();
	void* Context = Music->Data.Num() ? WiiAudioMusicLoad(&Music->Data(0),Music->Data.Num()) : NULL;
	Music->Data.Unload();
	return Context;
}

static UBOOL WiiAudioTestMusicInfo( UMusic* Music, INT& Channels, INT& Orders, INT& HigherOrder, INT& LastOrder )
{
	return Music && Music->Handle && Music->Handle!=(void*)-3
		? WiiAudioMusicGetInfo(Music->Handle,Channels,Orders,HigherOrder,LastOrder) : 0;
}

// Credits.umx and credits.utx share a package name, so the engine cannot load this song as a package.
static UBOOL WiiAudioTestLoadCredits()
{
	TArray<BYTE> File;
	if( !appLoadFileToArray(File,TEXT("../Music/Credits.umx")) )
		return 0;
	for( INT i=0; i<File.Num()-4; ++i )
	{
		if( appMemcmp(&File(i),"IMPM",4) )
			continue;
		void* Context = WiiAudioMusicLoad( &File(i), File.Num()-i );
		if( Context )
			WiiAudioMusicUnload( Context );
		return Context!=NULL;
	}
	return 0;
}

static void WiiAudioTestFinish()
{
	FWiiAudioStats Stats;
	WiiAudioGetStats( Stats );
	printf( "UTW_AUDIO stats blocks=%lu underruns=%lu max_mix_us=%lu mem1_free=%lu mem2_free=%lu\n",
		(unsigned long)Stats.BlocksMixed,
		(unsigned long)Stats.Underruns,
		(unsigned long)Stats.MaxMixMicroseconds,
		(unsigned long)appWiiMalloc().Mem1Free(),
		(unsigned long)appWiiMalloc().Mem2Free() );
	printf( "UTW_AUDIO music_stats render_max_us=%lu render_total_us=%llu peak=%lu energy=%llu clipped=%lu order=%d\n",
		(unsigned long)Stats.MusicMaxRenderMicroseconds,
		(unsigned long long)Stats.MusicTotalRenderMicroseconds,
		(unsigned long)Stats.MusicPeak,
		(unsigned long long)Stats.MusicSumSquares,
		(unsigned long)Stats.MusicClippedSamples,
		Stats.MusicOrder );
	appWiiMemLog( *GLog, TEXT("Audio test") );
	appWiiMalloc().HeapCheck();
	if( WiiAudioTestFailures )
		printf( "UTW_AUDIO FAIL cases %d 0\n", WiiAudioTestFailures );
	else
		printf( "UTW_AUDIO PASS\n" );
	WiiAudioTestStage = AUDIO_TEST_DONE;
}

static void WiiAudioTestBeginMusic()
{
	WiiAudioTestPlayer = WiiAudioTestViewport ? WiiAudioTestViewport->Actor : NULL;
	WiiAudioTestLevel = WiiAudioTestPlayer ? WiiAudioTestPlayer->GetLevel() : NULL;
	if( !WiiAudioTestPlayer || !WiiAudioTestLevel )
	{
		WiiAudioTestReport( "music_player_ready", 0 );
		WiiAudioTestFinish();
		return;
	}
	WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("UTW_AUDIO_TEST");
	WiiAudioTestFindSounds();
	WiiAudioTestLoadMusicPackages();
	WiiAudioTestReport( "music_files_found", WiiAudioTestMusicFileCount==30,
		WiiAudioTestMusicFileCount, 30 );
	WiiAudioTestReport( "music_packages_loaded", WiiAudioTestMusicCount==WiiAudioTestMusicFileCount-1,
		WiiAudioTestMusicCount, WiiAudioTestMusicFileCount );
	WiiAudioTestReport( "music_credits_loads", WiiAudioTestLoadCredits() );
	if( WiiAudioTestMusicCount<2 )
	{
		WiiAudioTestReport( "music_assets_available", 0, WiiAudioTestMusicCount, 2 );
		WiiAudioTestFinish();
		return;
	}
	WiiAudioTestSetMusicVolume( WiiAudioOriginalMusicVolume );
	WiiAudioStopAll();
	WiiAudioResetStats();
	if( !WiiAudioTestClientSetMusic(WiiAudioTestMusic[0],0,MTRAN_Instant) )
	{
		WiiAudioTestReport( "client_set_music_function", 0 );
		WiiAudioTestFinish();
		return;
	}
	WiiAudioResetStats();
	WiiAudioTestStage = AUDIO_TEST_MUSIC_PLAY_WAIT;
	WiiAudioTestStageTime = appSeconds();
}

static void WiiAudioTestSaveOtherAmbients()
{
	WiiAudioSavedAmbientCount = 0;
	for( INT i=0; i<WiiAudioTestLevel->Actors.Num() && WiiAudioSavedAmbientCount<WiiAudioAmbientSaveLimit; ++i )
	{
		AActor* Actor = WiiAudioTestLevel->Actors(i);
		if( Actor && Actor!=WiiAudioTestAmbient && Actor->AmbientSound )
		{
			FWiiAudioSavedAmbient& Saved = WiiAudioSavedAmbients[WiiAudioSavedAmbientCount++];
			Saved.Actor = Actor;
			Saved.Sound = Actor->AmbientSound;
			Actor->AmbientSound = NULL;
		}
	}
}

static void WiiAudioTestRestoreOtherAmbients()
{
	for( INT i=0; i<WiiAudioSavedAmbientCount; ++i )
		if( WiiAudioSavedAmbients[i].Actor && !WiiAudioSavedAmbients[i].Actor->bDeleteMe )
			WiiAudioSavedAmbients[i].Actor->AmbientSound = WiiAudioSavedAmbients[i].Sound;
	WiiAudioSavedAmbientCount = 0;
}

static void WiiAudioTestLoadAnnouncer()
{
	if( WiiAudioTestAnnouncer )
		return;
	UObject::LoadPackage( NULL, TEXT("../Sounds/Announcer.uax"), LOAD_NoWarn );
	for( TObjectIterator<USound> It; It; ++It )
		if( WiiAudioTestOuterIsAnnouncer(*It) )
		{
			if( !(*It)->Handle )
				WiiAudioTestAudio->RegisterSound( *It );
			if( !WiiAudioTestSoundSample(*It) )
				continue;
			WiiAudioTestAnnouncer = *It;
			break;
		}
}

static void WiiAudioTestCallAnnouncer()
{
	if( !WiiAudioTestAnnouncer )
	{
		WiiAudioTestReport( "announcer_loaded", 0 );
		WiiAudioTestStage = AUDIO_TEST_LEVEL_WAIT;
		WiiAudioTestStageTime = appSeconds();
		return;
	}
	struct FClientPlaySoundParms
	{
		USound* ASound;
		BITFIELD bInterrupt;
		BITFIELD bVolumeControl;
	} Params;
	Params.ASound = WiiAudioTestAnnouncer;
	Params.bInterrupt = 1;
	Params.bVolumeControl = 0;
	UFunction* Function = WiiAudioTestPlayer->FindFunction( FName(TEXT("ClientPlaySound")) );
	if( !Function )
	{
		WiiAudioTestReport( "announcer_function", 0 );
		WiiAudioTestStage = AUDIO_TEST_LEVEL_WAIT;
		WiiAudioTestStageTime = appSeconds();
		return;
	}
	WiiAudioResetStats();
	WiiAudioTestPlayer->ProcessEvent( Function, &Params );
	WiiAudioTestUpdateAudio();
	WiiAudioTestStage = AUDIO_TEST_ANNOUNCER_WAIT;
	WiiAudioTestStageTime = appSeconds();
}

void WiiAudioTestInit( UEngine* Engine )
{
	WiiAudioTestEngine = Engine;
	WiiAudioTestAudio = Cast<UWiiAudioSubsystem>( Engine ? Engine->Audio : NULL );
	WiiAudioTestViewport = Engine && Engine->Client && Engine->Client->Viewports.Num() ? Engine->Client->Viewports(0) : NULL;
	WiiAudioTestPlayer = WiiAudioTestViewport ? WiiAudioTestViewport->Actor : NULL;
	WiiAudioTestLevel = WiiAudioTestPlayer ? WiiAudioTestPlayer->GetLevel() : NULL;
	if( !WiiAudioTestEngine || !WiiAudioTestAudio || !WiiAudioTestViewport || !WiiAudioTestPlayer || !WiiAudioTestLevel )
	{
		WiiAudioTestReport( "audio_subsystem_ready", 0 );
		WiiAudioTestFinish();
		return;
	}
	WiiAudioOriginalPauser = WiiAudioTestLevel->GetLevelInfo()->Pauser;
	WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("UTW_AUDIO_TEST");
	WiiAudioOriginalPlayerLocation = WiiAudioTestPlayer->Location;
	WiiAudioOriginalViewTarget = WiiAudioTestPlayer->ViewTarget;
	for( INT i=0; i<WiiAudioTestLevel->Actors.Num(); ++i )
	{
		AActor* Actor = WiiAudioTestLevel->Actors(i);
		if( Actor && Actor->AmbientSound )
		{
			WiiAudioTestAmbient = Actor;
			break;
		}
	}
	WiiAudioTestAmbientSound = WiiAudioTestAmbient ? WiiAudioTestAmbient->AmbientSound : NULL;
	WiiAudioOriginalVolume = WiiAudioTestAudio->SoundVolume;
	WiiAudioOriginalMusicVolume = WiiAudioTestAudio->MusicVolume;
	WiiAudioTestAudio->SetViewport( NULL );
	WiiAudioTestAudio->SetViewport( WiiAudioTestViewport );
	WiiAudioTestSetMusicVolume( 0 );
	WiiAudioTestClientSetMusic( NULL, 255, MTRAN_Instant );
	WiiAudioStopAll();
	WiiAudioTestFindSounds();
	for( INT i=0; i<ARRAY_COUNT(WiiAudioTestPcm); ++i )
		WiiAudioTestPcm[i] = (SWORD)(sinf((FLOAT)i*2.f*(FLOAT)PI*440.f/48000.f)*12000.f);
	WiiAudioTestSample.Data = WiiAudioTestPcm;
	WiiAudioTestSample.Frames = ARRAY_COUNT(WiiAudioTestPcm);
	WiiAudioTestSample.SampleRate = 48000;
	WiiAudioTestSample.LoopStart = 0;
	WiiAudioTestSample.LoopEnd = ARRAY_COUNT(WiiAudioTestPcm);
	WiiAudioTestSample.Channels = 1;
	WiiAudioTestSample.BitsPerSample = 16;
	WiiAudioTestSample.Loop = 0;
	WiiAudioTestSample.Owner = NULL;
	WiiAudioTestSample.Next = NULL;
	WiiAudioTestStage = AUDIO_TEST_START;
	WiiAudioTestStageTime = appSeconds();
}

UBOOL WiiAudioTestTick( UEngine* Engine )
{
	(void)Engine;
	DOUBLE Now = appSeconds();
	FWiiAudioStats Stats;
	// A stopped voice fades out in the next block, so the silence is measured later.
	if( WiiAudioResetTime && Now>=WiiAudioResetTime )
	{
		WiiAudioResetStats();
		WiiAudioResetTime = 0.0;
	}
	switch( WiiAudioTestStage )
	{
	case AUDIO_TEST_START:
		if( !WiiAudioTestSound )
		{
			WiiAudioTestReport( "test_sound_loaded", 0 );
			WiiAudioTestReport( "slot_start", 0 );
			WiiAudioTestReport( "slot_replace", 0 );
			WiiAudioTestReport( "slot_not_interruptable", 0 );
			WiiAudioTestReport( "slot_stop_minus_one", 0 );
			WiiAudioTestStage = AUDIO_TEST_PITCH1_CLEAR;
			break;
		}
		WiiAudioTestReport( "test_sound_loaded", 1 );
		WiiAudioTestRealCase = 0;
		WiiAudioTestBeginRealCase();
		break;
	case AUDIO_TEST_REAL_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			const FWiiAudioPanCase& Case = WiiAudioPanCases[WiiAudioTestRealCase];
			FVector Location = WiiAudioTestWorldPosition( Case.X, Case.Z );
			WiiAudioResetStats();
			WiiAudioTestAudio->PlaySound( NULL, 200000 + WiiAudioTestRealCase*16 + SLOT_Interface*2,
				WiiAudioTestSound, Location, 1.f, Case.Radius, 1.f );
			WiiAudioTestUpdateAudio();
			WiiAudioTestStage = AUDIO_TEST_REAL_PLAY;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_REAL_PLAY:
		if( Now-WiiAudioTestStageTime >= 0.22 )
		{
			const FWiiAudioPanCase& Case = WiiAudioPanCases[WiiAudioTestRealCase];
			WiiAudioGetStats( Stats );
			QWORD Left = Stats.SumSquaresLeft;
			QWORD Right = Stats.SumSquaresRight;
			UBOOL Passed = 0;
			if( Case.Kind == 1 ) Passed = Left > Right*2 && Left > 100000;
			else if( Case.Kind == 2 ) Passed = Right > Left*2 && Right > 100000;
			else if( Case.Kind == 3 ) Passed = Left>0 && Right>0 && Left<Right*2 && Right<Left*2;
			else if( Case.Kind == 4 )
			{
				WiiAudioDistanceNearEnergy = Left+Right;
				Passed = WiiAudioDistanceNearEnergy > 100000;
			}
			else if( Case.Kind == 5 ) Passed = Left+Right > 100000 && (Left+Right)*2 < WiiAudioDistanceNearEnergy;
			else if( Case.Kind == 6 ) Passed = Left+Right < 100000;
			else Passed = Left+Right > 100000;
			WiiAudioTestReport( Case.Name, Passed, Left, Right );
			if( ++WiiAudioTestRealCase < ARRAY_COUNT(WiiAudioPanCases) )
				WiiAudioTestBeginRealCase();
			else
				WiiAudioTestRunSlotCases();
		}
		break;
	case AUDIO_TEST_SLOT_REPLACE:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "slot_started_playing", Stats.SumSquaresLeft+Stats.SumSquaresRight>0,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			USound* ReplacementSound = WiiAudioTestOtherSound ? WiiAudioTestOtherSound : WiiAudioTestSound;
			UBOOL Replacement = WiiAudioTestAudio->PlaySound(WiiAudioTestPlayer,WiiAudioTestSlotId,ReplacementSound,
				WiiAudioTestPlayer->Location,1.f,1600.f,1.f);
			WiiAudioTestReport( "slot_replace", Replacement );
			UBOOL NonInterruptable = !WiiAudioTestAudio->PlaySound(WiiAudioTestPlayer,WiiAudioTestSlotId|1,
				WiiAudioTestSound,WiiAudioTestPlayer->Location,1.f,1600.f,1.f);
			WiiAudioTestReport( "slot_not_interruptable", NonInterruptable );
			UBOOL Stopped = WiiAudioTestAudio->PlaySound(WiiAudioTestPlayer,WiiAudioTestSlotId,(USound*)-1,
				WiiAudioTestPlayer->Location,1.f,1600.f,1.f);
			WiiAudioTestReport( "slot_stop_minus_one", Stopped );
			WiiAudioTestUpdateAudio();
			WiiAudioResetTime = Now+0.06;
			WiiAudioTestStage = AUDIO_TEST_SLOT_STOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_SLOT_STOP_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "slot_stop_is_silent", Stats.SumSquaresLeft+Stats.SumSquaresRight<100000,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestStage = AUDIO_TEST_PITCH1_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_PITCH1_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			WiiAudioTestSample.Frames = 48000;
			WiiAudioTestSample.Loop = 0;
			WiiAudioTestSample.LoopStart = 0;
			WiiAudioTestSample.LoopEnd = 48000;
			WiiAudioResetStats();
			WiiAudioTestHandle = WiiAudioStart( &WiiAudioTestSample, 65536, 32767, 32767 );
			WiiAudioTestStage = AUDIO_TEST_PITCH1_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_PITCH1_WAIT:
		if( WiiAudioTestHandle && WiiAudioFinished(WiiAudioTestHandle) )
		{
			WiiAudioFirstPitchTime = Now-WiiAudioTestStageTime;
			WiiAudioTestReport( "pitch_1x_finished", WiiAudioFirstPitchTime>0.85 && WiiAudioFirstPitchTime<1.18,
				(QWORD)(WiiAudioFirstPitchTime*1000), 1000 );
			WiiAudioTestStage = AUDIO_TEST_PITCH2_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		else if( Now-WiiAudioTestStageTime > 1.5 )
		{
			WiiAudioTestReport( "pitch_1x_timeout", 0 );
			WiiAudioTestStage = AUDIO_TEST_PITCH2_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_PITCH2_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			WiiAudioTestHandle = WiiAudioStart( &WiiAudioTestSample, 131072, 32767, 32767 );
			WiiAudioTestStage = AUDIO_TEST_PITCH2_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_PITCH2_WAIT:
		if( WiiAudioTestHandle && WiiAudioFinished(WiiAudioTestHandle) )
		{
			WiiAudioSecondPitchTime = Now-WiiAudioTestStageTime;
			WiiAudioTestReport( "pitch_2x_half_time", WiiAudioFirstPitchTime>0.f &&
				Abs((FLOAT)(2.0*WiiAudioSecondPitchTime-WiiAudioFirstPitchTime)) < WiiAudioFirstPitchTime*0.08f,
				(QWORD)(WiiAudioFirstPitchTime*1000), (QWORD)(WiiAudioSecondPitchTime*1000) );
			WiiAudioTestStage = AUDIO_TEST_LOOP_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		else if( Now-WiiAudioTestStageTime > 1.0 )
		{
			WiiAudioTestReport( "pitch_2x_timeout", 0 );
			WiiAudioTestStage = AUDIO_TEST_LOOP_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_LOOP_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			if( !WiiAudioTestLoopAsset )
			{
				WiiAudioTestReport( "smpl_loop_asset", 0 );
				WiiAudioTestStage = AUDIO_TEST_NOLOOP_CLEAR;
				WiiAudioTestStageTime = Now;
				break;
			}
			WiiAudioResetStats();
			WiiAudioTestHandle = WiiAudioStart( WiiAudioTestLoopAsset, 65536, 32767, 32767 );
			WiiAudioTestStage = AUDIO_TEST_LOOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_LOOP_WAIT:
		if( Now-WiiAudioTestStageTime >= Max(0.18f,(FLOAT)WiiAudioTestLoopAsset->Frames/WiiAudioTestLoopAsset->SampleRate+0.08f) )
		{
			WiiAudioGetStats( Stats );
			UBOOL Passed = WiiAudioTestHandle && !WiiAudioFinished(WiiAudioTestHandle)
				&& Stats.SumSquaresLeft+Stats.SumSquaresRight > 100000;
			WiiAudioTestReport( "smpl_loop_past_length", Passed, Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioStop( WiiAudioTestHandle );
			WiiAudioTestStage = AUDIO_TEST_NOLOOP_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_NOLOOP_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			WiiAudioTestSample.Frames = 256;
			WiiAudioTestSample.Loop = 0;
			WiiAudioTestSample.LoopStart = 0;
			WiiAudioTestSample.LoopEnd = 256;
			WiiAudioTestHandle = WiiAudioStart( &WiiAudioTestSample, 65536, 32767, 32767 );
			WiiAudioTestStage = AUDIO_TEST_NOLOOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_NOLOOP_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioTestReport( "non_loop_finishes", WiiAudioTestHandle && WiiAudioFinished(WiiAudioTestHandle) );
			WiiAudioTestStage = AUDIO_TEST_STALE_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_STALE_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			WiiAudioTestSample.Frames = 256;
			WiiAudioTestSample.Loop = 0;
			WiiAudioOldHandle = WiiAudioStart( &WiiAudioTestSample, 65536, 32767, 32767 );
			WiiAudioTestStage = AUDIO_TEST_STALE_WAIT_OLD;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_STALE_WAIT_OLD:
		if( Now-WiiAudioTestStageTime >= 0.10 && WiiAudioFinished(WiiAudioOldHandle) )
		{
			WiiAudioTestSample.Loop = 1;
			WiiAudioTestSample.LoopStart = 0;
			WiiAudioTestSample.LoopEnd = 256;
			WiiAudioNewHandle = WiiAudioStart( &WiiAudioTestSample, 65536, 32767, 32767 );
			WiiAudioStop( WiiAudioOldHandle );
			WiiAudioTestStage = AUDIO_TEST_STALE_WAIT_NEW;
			WiiAudioTestStageTime = Now;
		}
		else if( Now-WiiAudioTestStageTime > 0.5 )
		{
			WiiAudioTestReport( "stale_handle_old_finished", 0 );
			WiiAudioTestStage = AUDIO_TEST_VOLUME_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_STALE_WAIT_NEW:
		if( Now-WiiAudioTestStageTime >= 0.06 )
		{
			WiiAudioTestReport( "stale_handle_does_not_stop_reuse", WiiAudioNewHandle && !WiiAudioFinished(WiiAudioNewHandle) );
			WiiAudioStop( WiiAudioNewHandle );
			WiiAudioTestStage = AUDIO_TEST_VOLUME_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_VOLUME_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioTestSetSoundVolume( 0 );
			WiiAudioResetStats();
			WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 220000+SLOT_Interface*2, WiiAudioTestSound,
				WiiAudioTestPlayer->Location, 1.f, 1600.f, 1.f );
			WiiAudioTestUpdateAudio();
			WiiAudioTestStage = AUDIO_TEST_VOLUME_ZERO_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_VOLUME_ZERO_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.16 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "sound_volume_zero_silent", Stats.SumSquaresLeft+Stats.SumSquaresRight==0,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 220000+SLOT_Interface*2, (USound*)-1,
				WiiAudioTestPlayer->Location, 1.f, 1600.f, 1.f );
			WiiAudioTestSetSoundVolume( WiiAudioOriginalVolume );
			WiiAudioResetStats();
			WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 220016+SLOT_Interface*2, WiiAudioTestSound,
				WiiAudioTestPlayer->Location, 1.f, 1600.f, 1.f );
			WiiAudioTestUpdateAudio();
			WiiAudioTestStage = AUDIO_TEST_VOLUME_RESTORED_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_VOLUME_RESTORED_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.18 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "sound_volume_restored", Stats.SumSquaresLeft+Stats.SumSquaresRight>100000,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 220016+SLOT_Interface*2, (USound*)-1,
				WiiAudioTestPlayer->Location, 1.f, 1600.f, 1.f );
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			if( !WiiAudioTestAmbient )
			{
				WiiAudioTestReport( "ambient_actor_found", 0 );
				WiiAudioTestReport( "ambient_starts_in_range", 0 );
				WiiAudioTestReport( "ambient_stops_out_of_range", 0 );
				WiiAudioTestReport( "ambient_pause_stops", 0 );
				WiiAudioTestReport( "ambient_note_destroy_stops", 0 );
				WiiAudioTestStage = AUDIO_TEST_ANNOUNCER_CLEAR;
				WiiAudioTestStageTime = Now;
				break;
			}
			WiiAudioTestSaveOtherAmbients();
			WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("");
			WiiAudioTestPlayer->ViewTarget = WiiAudioTestAmbient;
			WiiAudioTestPlayer->Location = WiiAudioTestAmbient->Location;
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_START_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_START_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.22 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_starts_in_range", Stats.SumSquaresLeft+Stats.SumSquaresRight>0,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestPlayer->ViewTarget = NULL;
			WiiAudioTestPlayer->Location = WiiAudioTestAmbient->Location + FVector(0,0,WiiAudioTestAmbient->WorldSoundRadius()+5000.f);
			WiiAudioTestUpdateAudio();
			WiiAudioResetTime = Now+0.06;
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_OUT_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_OUT_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.18 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_stops_out_of_range", Stats.SumSquaresLeft+Stats.SumSquaresRight<100000,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestPlayer->ViewTarget = WiiAudioTestAmbient;
			WiiAudioTestPlayer->Location = WiiAudioTestAmbient->Location;
			WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("");
			WiiAudioTestUpdateAudio();
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_PAUSE_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_PAUSE_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.15 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_restarts_after_range", Stats.SumSquaresLeft+Stats.SumSquaresRight>0,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("UTW_AUDIO_TEST");
			WiiAudioTestUpdateAudio();
			WiiAudioResetTime = Now+0.06;
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_PAUSE_STOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_PAUSE_STOP_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.16 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_pause_stops", Stats.SumSquaresLeft+Stats.SumSquaresRight<100000,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("");
			WiiAudioTestUpdateAudio();
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_NOTE_DESTROY_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_NOTE_DESTROY_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.15 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_restarted_for_destroy", Stats.SumSquaresLeft+Stats.SumSquaresRight>0,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestAudio->NoteDestroy( WiiAudioTestAmbient );
			WiiAudioTestAmbient->AmbientSound = NULL;
			WiiAudioResetTime = Now+0.06;
			WiiAudioTestStage = AUDIO_TEST_AMBIENT_NOTE_DESTROY_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_AMBIENT_NOTE_DESTROY_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.16 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "ambient_note_destroy_stops", Stats.SumSquaresLeft+Stats.SumSquaresRight<100000,
				Stats.SumSquaresLeft, Stats.SumSquaresRight );
			WiiAudioTestAmbient->AmbientSound = WiiAudioTestAmbientSound;
			WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("UTW_AUDIO_TEST");
			WiiAudioTestPlayer->Location = WiiAudioOriginalPlayerLocation;
			WiiAudioTestPlayer->ViewTarget = WiiAudioOriginalViewTarget;
			WiiAudioTestStage = AUDIO_TEST_ANNOUNCER_CLEAR;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_ANNOUNCER_CLEAR:
		if( Now-WiiAudioTestStageTime >= 0.12 )
		{
			WiiAudioTestAudio->SetViewport( NULL );
			WiiAudioTestAudio->SetViewport( WiiAudioTestViewport );
			WiiAudioTestLoadAnnouncer();
			if( WiiAudioTestAnnouncer )
			{
				WiiAudioTestSaveOtherAmbients();
				WiiAudioTestLevel->GetLevelInfo()->Pauser = TEXT("UTW_AUDIO_TEST");
				WiiAudioTestCallAnnouncer();
			}
			else
			{
				WiiAudioTestReport( "announcer_loaded", 0 );
				WiiAudioTestStage = AUDIO_TEST_LEVEL_WAIT;
				WiiAudioTestStageTime = Now;
			}
		}
		break;
	case AUDIO_TEST_ANNOUNCER_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.48 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "announcer_four_slots_no_clip", Stats.SumSquaresLeft+Stats.SumSquaresRight>0
				&& Stats.ClippedFrames==0,
				((QWORD)Stats.PeakLeft<<32)|Stats.PeakRight, Stats.SumSquaresLeft+Stats.SumSquaresRight );
			WiiAudioTestAmbient = NULL;
			WiiAudioTestRestoreOtherAmbients();
			WiiAudioTestLevel->GetLevelInfo()->Pauser = WiiAudioOriginalPauser;
			WiiAudioTestPlayer->Location = WiiAudioOriginalPlayerLocation;
			WiiAudioTestPlayer->ViewTarget = WiiAudioOriginalViewTarget;
			WiiAudioTestStage = AUDIO_TEST_LEVEL_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_LEVEL_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioTestSample.Frames = 48000;
			WiiAudioTestSample.Loop = 1;
			WiiAudioTestSample.LoopStart = 0;
			WiiAudioTestSample.LoopEnd = 48000;
			WiiAudioResetStats();
			WiiAudioTestHandle = WiiAudioStart( &WiiAudioTestSample, 65536, 22000, 22000 );
			WiiAudioTravelTime = appSeconds();
			WiiAudioTestEngine->SetClientTravel( WiiAudioTestViewport, TEXT("DM-Curse][?Game=Botpack.DeathMatchPlus?TimeLimit=0?FragLimit=0"), 0, TRAVEL_Absolute );
			WiiAudioTestStage = AUDIO_TEST_LEVEL_SOAK;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_LEVEL_SOAK:
		{
			APlayerPawn* Player = WiiAudioTestViewport ? WiiAudioTestViewport->Actor : NULL;
			ULevel* Level = Player ? Player->GetLevel() : NULL;
			const TCHAR* Map = Level && Level->GetOuter() ? Level->GetOuter()->GetName() : TEXT("");
			if( appStricmp(Map,TEXT("DM-Curse]["))==0 && !WiiAudioLevelChanged )
			{
				WiiAudioLevelChanged = 1;
				WiiAudioTravelMapTime = Now;
			}
			if( WiiAudioLevelChanged && Now-WiiAudioTravelMapTime >= 3.0 )
			{
				WiiAudioGetStats( Stats );
				FLOAT Elapsed = (FLOAT)(Now-WiiAudioTravelTime);
				FLOAT ExpectedBlocks = Elapsed*48000.f/1024.f;
				FLOAT BlockError = ExpectedBlocks>0.f ? Abs((FLOAT)Stats.BlocksMixed-ExpectedBlocks)/ExpectedBlocks : 1.f;
				UBOOL Passed = WiiAudioTestHandle && !WiiAudioFinished(WiiAudioTestHandle)
					&& Stats.Underruns==0 && BlockError<=0.02f;
				WiiAudioTestReport( "level_load_keeps_mixer_running", Passed, Stats.BlocksMixed, (QWORD)ExpectedBlocks );
				WiiAudioStop( WiiAudioTestHandle );
				WiiAudioTestHandle = 0;
				WiiAudioTestStage = AUDIO_TEST_MUSIC_START;
				WiiAudioTestStageTime = Now;
			}
			else if( Now-WiiAudioTestStageTime > 60.0 )
			{
				WiiAudioTestReport( "level_load_timeout", 0 );
				WiiAudioTestHandle = 0;
				WiiAudioTestStage = AUDIO_TEST_MUSIC_START;
				WiiAudioTestStageTime = Now;
			}
		}
		break;
	case AUDIO_TEST_MUSIC_START:
		if( Now-WiiAudioTestStageTime >= 0.10 )
			WiiAudioTestBeginMusic();
		break;
	case AUDIO_TEST_MUSIC_PLAY_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.35 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_plays", Stats.MusicSumSquares>0 && Stats.MusicOrder==0,
				Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioTestReport( "music_module_info", WiiAudioTestMusicInfo(WiiAudioTestMusic[0],
				WiiAudioTestMusicChannels,WiiAudioTestMusicOrders,WiiAudioTestMusicHigherOrder,WiiAudioTestMusicLastOrder),
				WiiAudioTestMusicOrders, WiiAudioTestMusicLastOrder );
			UBOOL Started = WiiAudioTestMusicHigherOrder>0
				&& WiiAudioTestClientSetMusic(WiiAudioTestMusic[0],(BYTE)WiiAudioTestMusicHigherOrder,MTRAN_Instant);
			WiiAudioTestReport( "music_section_request", Started, WiiAudioTestMusicHigherOrder, WiiAudioTestMusicLastOrder );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_SECTION_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_SECTION_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.35 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_section", WiiAudioTestAudio->CurrentSection==WiiAudioTestMusicHigherOrder
				&& Stats.MusicOrder==WiiAudioTestMusicHigherOrder && Stats.MusicSumSquares>0,
				Stats.MusicOrder, Stats.MusicSumSquares );
			WiiAudioTestClientSetMusic( WiiAudioTestMusic[0], 255, MTRAN_Instant );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_STOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_STOP_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.16 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_section_255", Stats.MusicSumSquares==0
				&& WiiAudioTestAudio->CurrentSection==255, Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioTestClientSetMusic( WiiAudioTestMusic[0], 0, MTRAN_Instant );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_RESTART_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_RESTART_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.30 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_section_255_restart", Stats.MusicSumSquares>0,
				Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioTestOldMusic = WiiAudioTestMusic[0];
			WiiAudioTestNewMusic = WiiAudioTestOtherMusic;
			WiiAudioResetStats();
			WiiAudioTestClientSetMusic( WiiAudioTestNewMusic, 0, MTRAN_Fade );
			WiiAudioTestMusicFadeStart = Now;
			WiiAudioTestStage = AUDIO_TEST_MUSIC_FADE_EARLY;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_FADE_EARLY:
		if( Now-WiiAudioTestStageTime >= 0.20 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestFadeEarlyEnergy = Stats.MusicSumSquares*1000/Max<QWORD>(Stats.MusicRawSumSquares,1);
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_FADE_LATE;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_FADE_LATE:
		if( Now-WiiAudioTestStageTime >= 0.20 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestFadeLateEnergy = Stats.MusicSumSquares*1000/Max<QWORD>(Stats.MusicRawSumSquares,1);
			UBOOL Fading = WiiAudioTestAudio->MusicFade < 0.8f
				&& WiiAudioTestFadeEarlyEnergy>WiiAudioTestFadeLateEnergy
				&& WiiAudioTestFadeLateEnergy>0;
			WiiAudioTestReport( "music_fade_energy_falls", Fading,
				WiiAudioTestFadeEarlyEnergy, WiiAudioTestFadeLateEnergy );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_FADE_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_FADE_WAIT:
		if( WiiAudioTestAudio->CurrentMusic==WiiAudioTestNewMusic
		&& WiiAudioTestOldMusic->Handle==NULL )
		{
			WiiAudioGetStats( Stats );
			DOUBLE Elapsed = Now-WiiAudioTestMusicFadeStart;
			WiiAudioTestReport( "music_fade", Stats.MusicSumSquares>0
				&& Elapsed>=0.9 && Elapsed<1.6,
				Stats.MusicSumSquares, (QWORD)(Elapsed*1000) );
			WiiAudioTestClientSetMusic( WiiAudioTestOldMusic, 0, MTRAN_FastFade );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_FAST_WAIT;
			WiiAudioTestStageTime = Now;
		}
		else if( Now-WiiAudioTestStageTime > 1.7 )
		{
			WiiAudioTestReport( "music_fade_timeout", 0 );
			WiiAudioTestClientSetMusic( WiiAudioTestMusic[0], 0, MTRAN_Instant );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_FAST_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_FAST_WAIT:
		if( WiiAudioTestAudio->CurrentMusic==WiiAudioTestOldMusic
		&& WiiAudioTestNewMusic->Handle==NULL )
		{
			DOUBLE Elapsed = Now-WiiAudioTestStageTime;
			WiiAudioTestReport( "music_fast_fade", Elapsed>=0.28 && Elapsed<0.7,
				(QWORD)(Elapsed*1000), 330 );
			if( !WiiAudioTestMusicInfo(WiiAudioTestOldMusic,WiiAudioTestMusicChannels,
				WiiAudioTestMusicOrders,WiiAudioTestMusicHigherOrder,WiiAudioTestMusicLastOrder)
			|| WiiAudioTestMusicLastOrder<1 || WiiAudioTestMusicLastOrder>254 )
			{
				WiiAudioTestReport( "music_loop_order_available", 0, WiiAudioTestMusicLastOrder, 254 );
				WiiAudioTestStage = AUDIO_TEST_MUSIC_ORDER_WAIT;
				WiiAudioTestStageTime = Now;
				break;
			}
			WiiAudioTestClientSetMusic( WiiAudioTestOldMusic, (BYTE)WiiAudioTestMusicLastOrder, MTRAN_Instant );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_LOOP_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_LOOP_WAIT:
		WiiAudioGetStats( Stats );
		if( Stats.MusicOrder>=0 && Stats.MusicOrder<WiiAudioTestMusicLastOrder )
		{
			WiiAudioTestReport( "music_loop", Stats.MusicSumSquares>0,
				Stats.MusicOrder, Stats.MusicSumSquares );
			INT Order = Max( WiiAudioTestMusicHigherOrder, 0 );
			TCHAR Command[64];
			appSprintf( Command, TEXT("MUSICORDER %d"), Order );
			WiiAudioResetStats();
			WiiAudioTestAudio->Exec( Command, *GLog );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_ORDER_WAIT;
			WiiAudioTestStageTime = Now;
		}
		else if( Now-WiiAudioTestStageTime > 60.0 )
		{
			WiiAudioTestReport( "music_loop_timeout", 0, Stats.MusicOrder, WiiAudioTestMusicLastOrder );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_ORDER_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_ORDER_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.30 )
		{
			WiiAudioGetStats( Stats );
			INT ExpectedOrder = Max( WiiAudioTestMusicHigherOrder, 0 );
			WiiAudioTestReport( "music_order_command", Stats.MusicOrder==ExpectedOrder,
				Stats.MusicOrder, ExpectedOrder );
			WiiAudioTestSetMusicVolume( 0 );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_VOLUME_ZERO_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_VOLUME_ZERO_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.15 )
		{
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_VOLUME_SILENT_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_VOLUME_SILENT_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.10 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_volume_zero", Stats.MusicSumSquares==0,
				Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioResetStats();
			WiiAudioTestSetMusicVolume( WiiAudioOriginalMusicVolume );
			WiiAudioTestStage = AUDIO_TEST_MUSIC_VOLUME_RESTORED_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_VOLUME_RESTORED_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.25 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_volume_restored", Stats.MusicSumSquares>0,
				Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioStopAll();
			WiiAudioResetStats();
			for( INT i=0; i<WII_AUDIO_VOICES; ++i )
			{
				FVector Location = WiiAudioTestPlayer->Location;
				WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 500000+i*16+SLOT_Interface*2,
					WiiAudioTestSound, Location, 0.5f, 1600.f, 1.f );
			}
			WiiAudioTestUpdateAudio();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_LOAD_MIX_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_LOAD_MIX_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.35 )
		{
			WiiAudioGetStats( Stats );
			printf( "UTW_AUDIO music_32_sounds max_mix_us=%lu\n", (unsigned long)Stats.MaxMixMicroseconds );
			WiiAudioTestReport( "music_32_sounds_under_21ms", Stats.MaxMixMicroseconds<21000
				&& Stats.MusicSumSquares>0, Stats.MaxMixMicroseconds, 21000 );
			WiiAudioStopAll();
			void* InfoContext = WiiAudioTestLoadMusicContext( WiiAudioTestNewMusic );
			INT OtherChannels = 0, HigherOrder = -1, LastOrder = -1;
			UBOOL Info = WiiAudioMusicGetInfo(InfoContext,OtherChannels,WiiAudioTestOtherOrders,HigherOrder,LastOrder);
			if( InfoContext )
				WiiAudioMusicUnload( InfoContext );
			UBOOL BadOrderRequested = Info && WiiAudioTestOtherOrders<255
				&& WiiAudioTestClientSetMusic(WiiAudioTestNewMusic,(BYTE)WiiAudioTestOtherOrders,MTRAN_Instant);
			WiiAudioTestReport( "music_bad_order_request", BadOrderRequested,
				WiiAudioTestOtherOrders, 255 );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_BAD_ORDER_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_BAD_ORDER_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.18 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_bad_order", Stats.MusicSumSquares==0
				&& WiiAudioTestAudio->CurrentMusic==WiiAudioTestNewMusic,
				Stats.MusicSumSquares, Stats.MusicOrder );
			static const BYTE BadModule[64] = { 'n','o','t',' ','a',' ','t','r','a','c','k','e','r' };
			void* BadContext = WiiAudioMusicLoad( BadModule, sizeof(BadModule) );
			WiiAudioTestReport( "music_bad_module", BadContext==NULL );
			if( BadContext )
				WiiAudioMusicUnload( BadContext );
			WiiAudioTestClientSetMusic( WiiAudioTestMusic[0], 0, MTRAN_Instant );
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_BAD_MODULE_WAIT;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_BAD_MODULE_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.30 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_bad_module_next_plays", Stats.MusicSumSquares>0,
				Stats.MusicSumSquares, Stats.MusicOrder );
			WiiAudioTestMusicIndex = 0;
			WiiAudioTestStage = AUDIO_TEST_MUSIC_ALL_START;
			WiiAudioTestStageTime = Now;
		}
		break;
	case AUDIO_TEST_MUSIC_ALL_START:
		if( Now-WiiAudioTestStageTime >= 0.08 )
		{
			WiiAudioTestClientSetMusic( NULL, 255, MTRAN_Instant );
			WiiAudioTestMusicMem1Before = appWiiMalloc().Mem1Free();
			WiiAudioTestMusicMem2Before = appWiiMalloc().Mem2Free();
			UMusic* Music = WiiAudioTestMusic[WiiAudioTestMusicIndex];
			WiiAudioTestMusicChannels = 0;
			UBOOL Started = WiiAudioTestClientSetMusic( Music, 0, MTRAN_Instant )
				&& WiiAudioTestMusicInfo(Music,WiiAudioTestMusicChannels,
					WiiAudioTestMusicOrders,WiiAudioTestMusicHigherOrder,WiiAudioTestMusicLastOrder);
			WiiAudioResetStats();
			WiiAudioTestStage = AUDIO_TEST_MUSIC_ALL_WAIT;
			WiiAudioTestStageTime = Now;
			if( !Started )
			{
				WiiAudioTestReport( "music_all_load", 0, WiiAudioTestMusicIndex, WiiAudioTestMusicCount );
				WiiAudioTestClientSetMusic( NULL, 255, MTRAN_Instant );
				WiiAudioTestStageTime = Now-2.0;
			}
		}
		break;
	case AUDIO_TEST_MUSIC_ALL_WAIT:
		if( Now-WiiAudioTestStageTime >= 2.0 )
		{
			WiiAudioGetStats( Stats );
			UMusic* Music = WiiAudioTestMusic[WiiAudioTestMusicIndex];
			WiiAudioTestClientSetMusic( NULL, 255, MTRAN_Instant );
			DWORD Mem1After = appWiiMalloc().Mem1Free();
			DWORD Mem2After = appWiiMalloc().Mem2Free();
			printf( "UTW_AUDIO music_all name=%s channels=%d render_max_us=%lu clipped=%lu mem1=%lu/%lu mem2=%lu/%lu\n",
				Music->GetFullName(), WiiAudioTestMusicChannels,
				(unsigned long)Stats.MusicMaxRenderMicroseconds,
				(unsigned long)Stats.MusicClippedSamples,
				(unsigned long)WiiAudioTestMusicMem1Before,(unsigned long)Mem1After,
				(unsigned long)WiiAudioTestMusicMem2Before,(unsigned long)Mem2After );
			DWORD Mem1Diff = Mem1After>WiiAudioTestMusicMem1Before
				? Mem1After-WiiAudioTestMusicMem1Before : WiiAudioTestMusicMem1Before-Mem1After;
			DWORD Mem2Diff = Mem2After>WiiAudioTestMusicMem2Before
				? Mem2After-WiiAudioTestMusicMem2Before : WiiAudioTestMusicMem2Before-Mem2After;
			UBOOL Passed = Stats.MusicSumSquares>0 && !Music->Handle
				&& Mem1Diff<=4096 && Mem2Diff<=4096;
			WiiAudioTestReport( "music_all_module", Passed, Stats.MusicSumSquares,
				((QWORD)Mem1After<<32)|Mem2After );
			if( ++WiiAudioTestMusicIndex < WiiAudioTestMusicCount )
			{
				WiiAudioTestStage = AUDIO_TEST_MUSIC_ALL_START;
				WiiAudioTestStageTime = Now;
			}
			else
			{
				WiiAudioTestClientSetMusic( WiiAudioTestMusic[0], 0, MTRAN_Instant );
				WiiAudioResetStats();
				WiiAudioLevelChanged = 0;
				WiiAudioTravelTime = Now;
				WiiAudioTestEngine->SetClientTravel( WiiAudioTestViewport,
					TEXT("DM-Deck16][?Game=Botpack.DeathMatchPlus?TimeLimit=0?FragLimit=0"), 0, TRAVEL_Absolute );
				WiiAudioTestStage = AUDIO_TEST_MUSIC_LEVEL_SOAK;
				WiiAudioTestStageTime = Now;
			}
		}
		break;
	case AUDIO_TEST_MUSIC_LEVEL_SOAK:
		{
			APlayerPawn* Player = WiiAudioTestViewport ? WiiAudioTestViewport->Actor : NULL;
			ULevel* Level = Player ? Player->GetLevel() : NULL;
			const TCHAR* Map = Level && Level->GetOuter() ? Level->GetOuter()->GetName() : TEXT("");
			if( appStricmp(Map,TEXT("DM-Deck16]["))==0 && !WiiAudioLevelChanged )
			{
				WiiAudioLevelChanged = 1;
				WiiAudioTestPlayer = Player;
				WiiAudioTestLevel = Level;
				WiiAudioTravelMapTime = Now;
			}
			if( WiiAudioLevelChanged && Now-WiiAudioTravelMapTime >= 3.0 )
			{
				WiiAudioGetStats( Stats );
				WiiAudioTestReport( "music_level_load", Stats.Underruns==0
					&& Player && Player->Song && WiiAudioTestAudio->CurrentMusic==Player->Song
					&& Stats.MusicSumSquares>0,
					Stats.Underruns, Stats.MusicSumSquares );
				WiiAudioResetStats();
				WiiAudioTestPlayer = Player;
				WiiAudioTestLevel = Level;
				WiiAudioTestFindSounds();
				WiiAudioTestAudio->PlaySound( WiiAudioTestPlayer, 600000+SLOT_Interface*2,
					WiiAudioTestSound, WiiAudioTestPlayer->Location, 0.5f, 1600.f, 1.f );
				WiiAudioTestUpdateAudio();
				WiiAudioTestPlayer = Player;
				WiiAudioTestLevel = Level;
				WiiAudioTestStage = AUDIO_TEST_MUSIC_FINAL_MIX_WAIT;
				WiiAudioTestStageTime = Now;
			}
			else if( Now-WiiAudioTestStageTime > 60.0 )
			{
				WiiAudioTestReport( "music_level_load_timeout", 0 );
				WiiAudioTestFinish();
			}
		}
		break;
	case AUDIO_TEST_MUSIC_FINAL_MIX_WAIT:
		if( Now-WiiAudioTestStageTime >= 0.35 )
		{
			WiiAudioGetStats( Stats );
			WiiAudioTestReport( "music_final_mix", Stats.MaxMixMicroseconds<21000
				&& Stats.MusicSumSquares>0, Stats.MaxMixMicroseconds, Stats.MusicSumSquares );
			WiiAudioStopAll();
			WiiAudioTestClientSetMusic( NULL, 255, MTRAN_Instant );
			WiiAudioTestFinish();
		}
		break;
	case AUDIO_TEST_DONE:
		return 1;
	default:
		break;
	}
	return 0;
}
