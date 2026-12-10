#include "Core.h"

#include <gccore.h>
#include <ogc/console.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "FOutputDeviceStdout.h"
#include "FOutputDeviceFile.h"
#include "FMallocWii.h"
#include "FFileManagerWii.h"
#include "WiiDrv.h"
#include "WiiVideo.h"
#include "FConfigCacheIni.h"
#include "FOutputDeviceAnsiError.h"
#include "FFeedbackContextAnsi.h"
#include "Engine.h"
#ifdef WII_PROFILE
#include "FWiiProfile.h"
void WiiProfileStartup();
void WiiProfileBeginFrames( UEngine* Engine );
void WiiProfileFrame( UEngine* Engine, DWORD FrameCycles, DWORD FrameNumber );
void WiiProfilePrintSummary();
#endif
#ifdef UT99WII_PROFILE_RUN
const TCHAR* WiiProfileRunStartupCommandLine();
void WiiProfileRunInit( UEngine* Engine );
UBOOL WiiProfileRunTick( UEngine* Engine );
void WiiProfileRunFinish();
#endif
#if defined(UT99WII_SMOKE_TEST) || defined(UT99WII_RENDER_SMOKE)
#include "GXDrv.h"
#endif
#ifdef UT99WII_FULL_SMOKE
void WiiFullSmokeSetFailure( const TCHAR* Reason );
UBOOL WiiFullSmokeTick( UEngine* Engine );
void WiiFullSmokeFinish( UEngine* Engine );
#endif
#ifdef UT99WII_INPUT_TEST
#include "WiiInput.h"
void WiiInputTestInit( UEngine* Engine );
UBOOL WiiInputTestTick( UEngine* Engine, INT TickCount );
#endif
#ifdef UT99WII_NET_TEST
#include "WiiInput.h"
const TCHAR* WiiNetTestStartupCommandLine();
void WiiNetTestInit( UEngine* Engine );
UBOOL WiiNetTestTick( UEngine* Engine );
#endif
#ifdef UT99WII_SETTINGS_TEST
UBOOL WiiSettingsTestRun();
#endif
extern void WiiSocketPollNet();
#ifdef UT99WII_AUDIO_TEST
#include "WiiAudio.h"
void WiiAudioTestInit( UEngine* Engine );
UBOOL WiiAudioTestTick( UEngine* Engine );
#endif
#if defined(UT99WII_ENDIAN_DUMP) || defined(UT99WII_MEM_TEST)
#include <fat.h>
#endif
#ifdef UT99WII_VIDEO_TEST
#include <math.h>
#include <ogc/lwp_watchdog.h>
#endif
#ifdef UT99WII_TEX_TEST
UBOOL RunWiiTextureTest();
#endif
#ifdef UT99WII_DRAW_TEST
UBOOL RunWiiDrawTest();
#endif
#ifdef UT99WII_DRV_TEST
#include <pthread.h>
#include <ogc/lwp.h>
#include <ogc/cond.h>
#include <ogc/mutex.h>
#include <malloc.h>
#include <sys/time.h>
#endif

static FOutputDeviceFile WiiLogFile;
static FOutputDeviceStdout WiiStdoutLog;
#ifdef WII_PROFILE
static UBOOL GProfileStarted = 0;
#endif

static UBOOL SetWiiLogFilename()
{
#ifdef UT99WII_LOG_FILE
	char Filename[1024];
	int Written = snprintf( Filename, sizeof(Filename), "%sut99wii.log", appBaseDir() );
	if( Written < 0 || (size_t)Written >= sizeof(Filename) )
		return 0;
	appStrcpy( WiiLogFile.Filename, appFromAnsi(Filename) );
#endif
	return 1;
}

static FOutputDevice* WiiEngineLog()
{
#ifdef UT99WII_LOG_FILE
	return &WiiLogFile;
#else
	return &WiiStdoutLog;
#endif
}

#ifdef UT99WII_ENDIAN_DUMP
#include "UnEndianDump.h"
#include "UnEndianDumpEngine.h"

extern void appRenderEndianDumpSelfTest( FOutputDevice& Out );

static void RunEndianDumpSelfTests( FOutputDevice& Out )
{
	appDumpEngineEndianSelfTest( Out );
	appRenderEndianDumpSelfTest( Out );
}

// Same package list as tools/endian_dump_test.sh; the dump lands on SD for the host-side diff.
static void RunEndianDump()
{
	// Headless Dolphin has no screen, so send the engine log to its OSReport UART.
	SYS_STDIO_Report( true );
	if( !fatInitDefault() )
	{
		printf( "UTW_ENDIAN_DUMP FAIL: SD mount\n" );
		return;
	}
	FMallocWii& Malloc = appWiiMalloc();
	FOutputDeviceStdout Log;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	FFileManagerWii FileManager;
	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = GIsGuarded = 1;
	UBOOL Ok = 0;
	try
	{
		appInit( TEXT("UT99Wii"), TEXT(""), &Malloc, &Log, &Error, &Warn,
			&FileManager, FConfigCacheIni::Factory, 0 );
		appWiiMemLog( Log, TEXT("Boot") );
		appSetEndianDumpCallbacks( appDumpEngineBulkObject, RunEndianDumpSelfTests );
		UObject::SetLanguage( TEXT("int") );
		GIsClient = GIsServer = GIsEditor = GIsScriptable = 1;
		if( !FileManager.SetDefaultDirectory( TEXT("sd:/apps/ut99wii/System") ) )
		{
			printf( "UTW_ENDIAN_DUMP FAIL: sd:/apps/ut99wii/System missing\n" );
			return;
		}
		const TCHAR* Files[] =
		{
			TEXT("Core.u"), TEXT("Engine.u"), TEXT("BotPack.u"), TEXT("../Maps/DM-Deck16][.unr")
		};
		Ok = appEndianDumpPackages( Files, ARRAY_COUNT(Files), TEXT("sd:/apps/ut99wii/endian-dump.txt") );
	}
	catch( ... )
	{
		printf( "UTW_ENDIAN_DUMP FAIL: %s\n", GErrorHist );
	}
	fatUnmount( "sd:" );
	printf( Ok ? "UTW_ENDIAN_DUMP DONE\n" : "UTW_ENDIAN_DUMP FAIL\n" );
}
#endif

#ifdef UT99WII_MEM_TEST
static ULevel* LoadMemoryTestLevel( const TCHAR* Filename )
{
	return (ULevel*)UObject::StaticLoadObject( ULevel::StaticClass(), NULL, TEXT("MyLevel"), Filename, LOAD_NoFail, NULL );
}

static void RunMemoryBudgetTest()
{
	SYS_STDIO_Report( true );
	if( !fatInitDefault() )
	{
		printf( "UTW_MEM_TEST FAIL: SD mount\n" );
		return;
	}
	FOutputDeviceStdout Log;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	FFileManagerWii FileManager;
	FMallocWii& Malloc = appWiiMalloc();
	const char* Stage = "appInit";
	UBOOL Ok = 0;
	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = GIsGuarded = 1;
	try
	{
		// The ini search paths load inside appInit, so the data folder comes first.
		if( !FileManager.SetDefaultDirectory( TEXT("sd:/apps/ut99wii/System") ) )
		{
			Stage = "sd:/apps/ut99wii/System missing";
			throw Stage;
		}
		appInit( TEXT("UT99Wii"), TEXT("INI=UnrealTournament.ini"), &Malloc, &Log, &Error, &Warn,
			&FileManager, FConfigCacheIni::Factory, 0 );
		UObject::SetLanguage( TEXT("int") );
		GIsEditor = 0;
		GIsClient = GIsServer = GIsScriptable = 1;
		GCache.Init( GIsClient ? WII_GCACHE_BYTES : 1024 * 1024, 4096 );
		appWiiMemLog( Log, TEXT("Boot") );

		Stage = "UTMenu.UTConsole";
		UClass* ConsoleClass = (UClass*)UObject::StaticLoadObject( UClass::StaticClass(), NULL,
			TEXT("UTMenu.UTConsole"), NULL, LOAD_NoFail, NULL );
		if( !ConsoleClass )
			throw Stage;
		ConsoleClass->AddToRoot();
		Stage = "Botpack.DeathMatchPlus";
		UClass* GameClass = (UClass*)UObject::StaticLoadObject( UClass::StaticClass(), NULL,
			TEXT("Botpack.DeathMatchPlus"), NULL, LOAD_NoFail, NULL );
		if( !GameClass )
			throw Stage;
		GameClass->AddToRoot();
		Stage = "Entry";
		ULevel* Entry = LoadMemoryTestLevel( TEXT("../Maps/Entry.unr") );
		if( !Entry )
			throw Stage;
		Entry->AddToRoot();
		Stage = "UT-Logo-Map";
		ULevel* Logo = LoadMemoryTestLevel( TEXT("../Maps/UT-Logo-Map.unr") );
		if( !Logo )
			throw Stage;
		Logo->AddToRoot();
		appWiiMemLog( Log, TEXT("Menu") );

		const TCHAR* MapNames[] = { TEXT("DM-Deck16]["), TEXT("CTF-Coret"), TEXT("AS-HiSpeed") };
		const TCHAR* MapFiles[] =
		{
			TEXT("../Maps/DM-Deck16][.unr"),
			TEXT("../Maps/CTF-Coret.unr"),
			TEXT("../Maps/AS-HiSpeed.unr")
		};
		ULevel* PreviousLevel = NULL;
		for( INT i=0; i<ARRAY_COUNT(MapNames); ++i )
		{
			if( PreviousLevel )
			{
				PreviousLevel->RemoveFromRoot();
				PreviousLevel = NULL;
			}
			UObject::CollectGarbage( RF_Native );
			Stage = appToAnsi( MapNames[i] );
			ULevel* Level = LoadMemoryTestLevel( MapFiles[i] );
			if( !Level )
				throw Stage;
			Level->AddToRoot();
			PreviousLevel = Level;
			appWiiMemLog( Log, MapNames[i] );
			Malloc.HeapCheck();
		}
		Ok = 1;
	}
	catch( ... )
	{
		printf( "UTW_MEM_TEST FAIL: %s: %s\n", Stage, GErrorHist );
	}
	fatUnmount( "sd:" );
	printf( Ok ? "UTW_MEM_TEST DONE\n" : "UTW_MEM_TEST FAIL: test stopped\n" );
}
#endif

#ifdef UT99WII_DRV_TEST
static pthread_mutex_t WiiTestPthreadMutex = PTHREAD_MUTEX_INITIALIZER;
static volatile INT WiiTestPthreadCount = 0;
static volatile UBOOL WiiTestDetachedDone = 0;
static mutex_t WiiTestLwpMutex;
static cond_t WiiTestLwpCondition;
static volatile UBOOL WiiTestLwpReady = 0;

static void* WiiTestPthreadEntry( void* Arg )
{
	pthread_mutex_lock( &WiiTestPthreadMutex );
	++WiiTestPthreadCount;
	pthread_mutex_unlock( &WiiTestPthreadMutex );
	if( Arg )
		WiiTestDetachedDone = 1;
	return (void*)1;
}

static void* WiiTestLwpEntry( void* Arg )
{
	LWP_MutexLock( WiiTestLwpMutex );
	WiiTestLwpReady = 1;
	LWP_CondSignal( WiiTestLwpCondition );
	LWP_MutexUnlock( WiiTestLwpMutex );
	return NULL;
}

static DOUBLE WiiTestWallSeconds()
{
	struct timeval Time;
	gettimeofday( &Time, NULL );
	return (DOUBLE)Time.tv_sec + (DOUBLE)Time.tv_usec / 1000000.0;
}

static UBOOL WiiTestHasName( TArray<FString>& Names, const TCHAR* Name )
{
	for( INT i=0; i<Names.Num(); ++i )
		if( appStricmp( *Names(i), Name ) == 0 )
			return 1;
	return 0;
}

static UBOOL WiiTestHasDotEntry( TArray<FString>& Names )
{
	for( INT i=0; i<Names.Num(); ++i )
		if( appStrcmp( *Names(i), TEXT(".") ) == 0 || appStrcmp( *Names(i), TEXT("..") ) == 0 )
			return 1;
	return 0;
}

static UBOOL WiiTestConfigEquals( const TCHAR* Section, const TCHAR* Key, const TCHAR* Expected )
{
	const TCHAR* Value = GConfig->GetStr( Section, Key );
	return Value && appStricmp( Value, Expected ) == 0;
}

static UBOOL WiiTestConfigSectionHas( const TCHAR* Section, const TCHAR* Expected, const TCHAR* Filename=NULL )
{
	TCHAR Values[1024];
	if( !GConfig->GetSection( Section, Values, ARRAY_COUNT(Values), Filename ) )
		return 0;
	for( TCHAR* Entry=Values; *Entry; Entry+=appStrlen(Entry)+1 )
		if( appStricmp( Entry, Expected ) == 0 )
			return 1;
	return 0;
}

static const TCHAR* RunWiiDrvSelfTests( FFileManagerWii& FileManager )
{
	if( !WiiDrvDataRoot() || !strstr( appBaseDir(), "System/" ) )
		return TEXT("mount, root, or appBaseDir");
	if( !FileManager.SetDefaultDirectory( appBaseDir() ) )
		return TEXT("System directory");
	FILE* CaseFile = fopen( "cORE.U", "rb" );
	if( !CaseFile )
		return TEXT("case-insensitive open");
	fclose( CaseFile );
	TArray<FString> PackageFiles = FileManager.FindFiles( TEXT("*.U"), 1, 0 );
	TArray<FString> LiteralFiles = FileManager.FindFiles( TEXT("cORE.U"), 1, 0 );
	if( !WiiTestHasName(PackageFiles,TEXT("Core.u")) || !WiiTestHasName(LiteralFiles,TEXT("Core.u")) )
		return TEXT("case-insensitive FindFiles");

	const TCHAR* TestTree = TEXT("./utw11-driver-test/one/two/leaf");
	FileManager.DeleteDirectory( TEXT("./utw11-driver-test"), 0, 1 );
	if( !FileManager.MakeDirectory( TestTree, 1 ) || !FileManager.MakeDirectory( TestTree, 0 ) )
		return TEXT("MakeDirectory tree");
	TArray<FString> Directories = FileManager.FindFiles( TEXT("./utw11-driver-test/one/two/*"), 0, 1 );
	TArray<FString> FilesOnly = FileManager.FindFiles( TEXT("./utw11-driver-test/one/two/*"), 1, 0 );
	TArray<FString> DirectoriesAsFiles = FileManager.FindFiles( TEXT("./utw11-driver-test/one/two/leaf"), 1, 0 );
	TArray<FString> FilesAsDirectories = FileManager.FindFiles( TEXT("./utw11-driver-test/one/two/leaf"), 0, 1 );
	if( !WiiTestHasName(Directories,TEXT("leaf")) || FilesOnly.Num()!=0 ||
		DirectoriesAsFiles.Num()!=0 || !WiiTestHasName(FilesAsDirectories,TEXT("leaf")) ||
		WiiTestHasDotEntry(Directories) || WiiTestHasDotEntry(FilesOnly) )
		return TEXT("FindFiles file and directory flags");

	FArchive* Writer = FileManager.CreateFileWriter( TEXT("./utw11-driver-test/one/two/leaf/source.tmp"), 0, GError );
	if( !Writer )
		return TEXT("create test file");
	Writer->Serialize( (void*)"one", 3 );
	Writer->Close();
	delete Writer;
	Writer = FileManager.CreateFileWriter( TEXT("./utw11-driver-test/one/two/leaf/source.tmp"), FILEWRITE_Append, GError );
	if( !Writer )
		return TEXT("append test file");
	Writer->Serialize( (void*)"-two", 4 );
	Writer->Close();
	delete Writer;
	FArchive* Reader = FileManager.CreateFileReader( TEXT("./utw11-driver-test/one/two/leaf/source.tmp"), 0, GError );
	char Contents[8] = { 0 };
	if( !Reader )
		return TEXT("read test file");
	Reader->Serialize( Contents, 7 );
	Reader->Close();
	delete Reader;
	if( strcmp( Contents, "one-two" ) != 0 )
		return TEXT("write, append, read-back");
	Writer = FileManager.CreateFileWriter( TEXT("./utw11-driver-test/one/two/leaf/suffix.U.bak"), 0, GError );
	if( !Writer )
		return TEXT("create wildcard test file");
	Writer->Close();
	delete Writer;
	TArray<FString> SuffixFiles = FileManager.FindFiles( TEXT("./utw11-driver-test/one/two/leaf/*.U"), 1, 0 );
	if( WiiTestHasName(SuffixFiles,TEXT("suffix.U.bak")) )
		return TEXT("FindFiles suffix match");
	if( !FileManager.Move( TEXT("./utw11-driver-test/one/two/leaf/moved.tmp"), TEXT("./utw11-driver-test/one/two/leaf/source.tmp"), 1, 0, 0 ) ||
		FileManager.FileSize(TEXT("./utw11-driver-test/one/two/leaf/source.tmp"))>=0 ||
		FileManager.FileSize(TEXT("./utw11-driver-test/one/two/leaf/moved.tmp"))!=7 )
		return TEXT("Move test file");
	if( !FileManager.Delete( TEXT("./utw11-driver-test/one/two/leaf/moved.tmp"), 1, 0 ) ||
		!FileManager.Delete( TEXT("./utw11-driver-test/one/two/leaf/suffix.U.bak"), 1, 0 ) ||
		!FileManager.DeleteDirectory( TEXT("./utw11-driver-test"), 1, 1 ) )
		return TEXT("delete test tree");

	DOUBLE LastSeconds = appSeconds();
	DOUBLE StartSeconds = LastSeconds;
	DOUBLE WallStart = WiiTestWallSeconds();
	while( appSeconds() - StartSeconds < 2.0 )
	{
		DOUBLE Now = appSeconds();
		if( Now < LastSeconds )
			return TEXT("appSeconds monotonic");
		LastSeconds = Now;
		usleep( 10000 );
	}
	DOUBLE AppElapsed = appSeconds() - StartSeconds;
	DOUBLE WallElapsed = WiiTestWallSeconds() - WallStart;
	if( WallElapsed <= 0.0 || Abs(AppElapsed-WallElapsed)/WallElapsed > 0.05 )
		return TEXT("appSeconds versus gettimeofday");
	DWORD BeforeWrap = 0xfffffff0U;
	DWORD AfterWrap = 0x00000010U;
	if( AfterWrap - BeforeWrap != 32U )
		return TEXT("32-bit cycle wrap arithmetic");
	DWORD CycleStart = appCycles();
	DOUBLE SecondsStart = appSeconds();
	appSleep( 0.25f );
	DWORD CycleDelta = appCycles() - CycleStart;
	DOUBLE SecondsDelta = appSeconds() - SecondsStart;
	DOUBLE CycleSeconds = (DOUBLE)CycleDelta * GSecondsPerCycle;
	if( SecondsDelta <= 0.0 || Abs(CycleSeconds-SecondsDelta)/SecondsDelta > 0.01 )
		return TEXT("appCycles time base rate");
	DOUBLE TimebaseWrapSeconds = 4294967296.0 * GSecondsPerCycle;
	DOUBLE AbsoluteSeconds = appSeconds();
	DOUBLE WrappedSeconds = AbsoluteSeconds - (DOUBLE)(u64)(AbsoluteSeconds/TimebaseWrapSeconds) * TimebaseWrapSeconds;
	DOUBLE LowCycleSeconds = (DOUBLE)appCycles() * GSecondsPerCycle;
	if( Abs(LowCycleSeconds-WrappedSeconds) > TimebaseWrapSeconds*0.01 )
		return TEXT("appCycles absolute time agreement");
	DOUBLE SleepStart = appSeconds();
	appSleep( 0.0f );
	appSleep( -1.0f );
	if( appSeconds()-SleepStart > 0.5 )
		return TEXT("appSleep zero and negative");
	SleepStart = appSeconds();
	appSleep( 0.25f );
	if( appSeconds()-SleepStart < 0.20 || appSeconds()-SleepStart > 0.50 )
		return TEXT("appSleep duration");

	WiiTestPthreadCount = 0;
	pthread_t Thread;
	if( pthread_create(&Thread,NULL,WiiTestPthreadEntry,NULL) || pthread_join(Thread,NULL) || WiiTestPthreadCount!=1 )
		return TEXT("pthread create, join, or mutex");
	pthread_attr_t Attributes;
	pthread_attr_init( &Attributes );
	pthread_attr_setdetachstate( &Attributes, PTHREAD_CREATE_DETACHED );
	WiiTestDetachedDone = 0;
	if( pthread_create(&Thread,&Attributes,WiiTestPthreadEntry,(void*)1) )
		return TEXT("pthread detached create");
	pthread_attr_destroy( &Attributes );
	DOUBLE ThreadTimeout = appSeconds() + 3.0;
	while( !WiiTestDetachedDone && appSeconds()<ThreadTimeout )
		appSleep( 0.01f );
	if( !WiiTestDetachedDone || WiiTestPthreadCount!=2 )
		return TEXT("pthread detached thread");
	pthread_mutex_destroy( &WiiTestPthreadMutex );

	LWP_MutexInit( &WiiTestLwpMutex, false );
	LWP_CondInit( &WiiTestLwpCondition );
	WiiTestLwpReady = 0;
	void* LwpStack = memalign( 32, 64 * 1024 );
	if( !LwpStack )
		return TEXT("LWP thread stack allocation");
	lwp_t LwpThread;
	if( LWP_CreateThread(&LwpThread,WiiTestLwpEntry,NULL,LwpStack,64*1024,64) )
		return TEXT("LWP thread create");
	LWP_MutexLock( WiiTestLwpMutex );
	while( !WiiTestLwpReady )
		LWP_CondWait( WiiTestLwpCondition, WiiTestLwpMutex );
	LWP_MutexUnlock( WiiTestLwpMutex );
	LWP_JoinThread( LwpThread, NULL );
	free( LwpStack );
	if( !WiiTestLwpReady )
		return TEXT("LWP mutex and condition");

	INT CacheSize = 0;
	TCHAR UserName[256];
	if( !GConfig || !GConfig->GetInt(TEXT("Engine.GameEngine"),TEXT("CacheSizeMegs"),CacheSize) || CacheSize!=4 ||
		!WiiTestConfigSectionHas(TEXT("Core.System"),TEXT("Paths=../System/*.u")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("GameRenderDevice"),TEXT("GXDrv.GXRenderDevice")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("WindowedRenderDevice"),TEXT("GXDrv.GXRenderDevice")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("RenderDevice"),TEXT("GXDrv.GXRenderDevice")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("AudioDevice"),TEXT("WiiDrv.WiiAudioSubsystem")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("ViewportManager"),TEXT("WiiDrv.WiiClient")) ||
		!WiiTestConfigEquals(TEXT("Engine.GameEngine"),TEXT("UseSound"),TEXT("True")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("NetworkDevice"),TEXT("IpDrv.TcpNetDriver")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("Console"),TEXT("UTMenu.UTConsole")) ||
		!WiiTestConfigEquals(TEXT("WiiDrv.WiiClient"),TEXT("UseVSync"),TEXT("True")) ||
		!WiiTestConfigEquals(TEXT("WiiDrv.WiiClient"),TEXT("SafeArea"),TEXT("7")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("GameEngine"),TEXT("Engine.GameEngine")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("Render"),TEXT("Render.Render")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("Input"),TEXT("Engine.Input")) ||
		!WiiTestConfigEquals(TEXT("Engine.Engine"),TEXT("Canvas"),TEXT("Engine.Canvas")) ||
		!GConfig->GetString(TEXT("DefaultPlayer"),TEXT("Name"),UserName,ARRAY_COUNT(UserName),TEXT("User")) ||
		appStricmp(UserName,TEXT("Player"))!=0 )
		return TEXT("Wii UnrealTournament.ini and User.ini values");
	TCHAR InputSection[256];
	if( !GConfig->GetSection(TEXT("Engine.Input"),InputSection,ARRAY_COUNT(InputSection),TEXT("User")) )
		return TEXT("User.ini Engine.Input section");

	GIsRequestingExit = 0;
	WiiDrvClearLatchesForTest();
	WiiDrvLatchHome();
	WiiDrvPump();
	if( !GIsRequestingExit )
		return TEXT("HOME latch and main-loop pump");
	GIsRequestingExit = 0;
	WiiDrvClearLatchesForTest();
	WiiDrvLatchReset();
	WiiDrvPump();
	if( !GIsRequestingExit )
		return TEXT("reset latch and main-loop pump");
	GIsRequestingExit = 0;
	WiiDrvClearLatchesForTest();
	WiiDrvLatchPower();
	WiiDrvPump();
	if( !GIsRequestingExit )
		return TEXT("power latch and main-loop pump");
	GIsRequestingExit = 0;
	WiiDrvClearLatchesForTest();
	return NULL;
}
#endif

#if !defined(UT99WII_DRV_TEST) && !defined(UT99WII_MEM_TEST) && !defined(UT99WII_ENDIAN_DUMP) && !defined(UT99WII_VIDEO_TEST) && !defined(UT99WII_TEX_TEST) && !defined(UT99WII_DRAW_TEST)
static UEngine* InitWiiEngine()
{
	guard(InitWiiEngine);
	DOUBLE LoadTime = appSeconds();
	GExec = NULL;

	INT FirstRun = 0;
	if( FirstRun < ENGINE_VERSION )
		FirstRun = ENGINE_VERSION;
	GConfig->SetInt( TEXT("FirstRun"), TEXT("FirstRun"), FirstRun );

	UClass* EngineClass = UObject::StaticLoadClass(
		UGameEngine::StaticClass(), NULL, TEXT("ini:Engine.Engine.GameEngine"), NULL, LOAD_NoFail, NULL );
	UEngine* Engine = ConstructObject<UEngine>( EngineClass );
	Engine->Init();
	debugf( TEXT("Startup time: %f seconds."), appSeconds()-LoadTime );
	DWORD DiscCalls, DiscSectors;
	FLOAT DiscMs;
	WiiDrvDiscReadStats( DiscCalls, DiscSectors, DiscMs );
	debugf( TEXT("Disc reads: calls=%u sectors=%u peak file readers=%i"), DiscCalls, DiscSectors, FArchiveWiiReader::PeakOpenReaders() );
	return Engine;
	unguard;
}

#ifdef UT99WII_SMOKE_TEST
struct FWiiSmokeBot
{
	APawn* Pawn;
	FVector LastLocation;
	FLOAT Travelled;
};

static void WiiSmokeSetFailure( const TCHAR*& Failure, const TCHAR* Reason )
{
	if( !Failure )
		Failure = Reason;
}

static void WiiSmokeObserveBots( ULevel* Level, UClass* BotClass, TArray<FWiiSmokeBot>& Samples, UBOOL& AnyBotMoved )
{
	if( !Level || !BotClass )
		return;

	for( INT i=0; i<Level->Actors.Num(); ++i )
	{
		APawn* Pawn = Cast<APawn>( Level->Actors(i) );
		if( !Pawn || Pawn->bDeleteMe || Pawn->Health<=0 || !Pawn->IsA(BotClass) )
			continue;

		INT SampleIndex = INDEX_NONE;
		for( INT j=0; j<Samples.Num(); ++j )
			if( Samples(j).Pawn==Pawn )
			{
				SampleIndex = j;
				break;
			}

		if( SampleIndex==INDEX_NONE )
		{
			FWiiSmokeBot Sample;
			Sample.Pawn = Pawn;
			Sample.LastLocation = Pawn->Location;
			Sample.Travelled = 0.f;
			Samples.AddItem( Sample );
		}
		else
		{
			// A step over 64 units is a respawn or a teleport, not walking.
			FWiiSmokeBot& Sample = Samples(SampleIndex);
			FLOAT Step = (Pawn->Location-Sample.LastLocation).Size();
			if( Step<64.f )
				Sample.Travelled += Step;
			Sample.LastLocation = Pawn->Location;
			if( Sample.Travelled>100.f )
				AnyBotMoved = 1;
		}
	}
}

static void RunWiiSmokeChecks( UGameEngine* Engine, INT TickCount, UClass* BotClass, UBOOL AnyBotMoved )
{
	const TCHAR* Failure = NULL;
	UBOOL EntryLoaded = Engine->GEntry!=NULL;
	ULevel* GLevel = Engine->GLevel;
	const TCHAR* MapName = GLevel && GLevel->GetOuter() ? GLevel->GetOuter()->GetName() : TEXT("None");
	UBOOL CorrectMap = GLevel && appStricmp( MapName, TEXT("DM-Deck16][") )==0;
	INT AliveBots = 0;
	FLOAT GameTime = 0.f;
	INT ComplexCalls = 0, GouraudCalls = 0, TileCalls = 0;
	UNullRenderDevice* NullDevice = NULL;
	UGXRenderDevice* GXDevice = NULL;

	if( GLevel && GLevel->GetLevelInfo() )
		GameTime = GLevel->GetLevelInfo()->TimeSeconds;
	if( Engine && Engine->Client && Engine->Client->Viewports.Num() )
	{
		NullDevice = Cast<UNullRenderDevice>( Engine->Client->Viewports(0)->RenDev );
		GXDevice = Cast<UGXRenderDevice>( Engine->Client->Viewports(0)->RenDev );
	}
	if( NullDevice )
		NullDevice->GetDrawCallCounts( ComplexCalls, GouraudCalls, TileCalls );
	else if( GXDevice )
		GXDevice->GetDrawCallCounts( ComplexCalls, GouraudCalls, TileCalls );
	if( GLevel && BotClass )
		for( INT i=0; i<GLevel->Actors.Num(); ++i )
		{
			APawn* Pawn = Cast<APawn>( GLevel->Actors(i) );
			if( Pawn && !Pawn->bDeleteMe && Pawn->Health>0 && Pawn->IsA(BotClass) )
				++AliveBots;
		}

	printf( "UTW_SMOKE entry loaded: %s\n", EntryLoaded ? "yes" : "no" );
	printf( "UTW_SMOKE map: %s\n", appToAnsi(MapName) );
	printf( "UTW_SMOKE ticks: %d\n", TickCount );
	printf( "UTW_SMOKE bots alive/in level: %d\n", AliveBots );
	printf( "UTW_SMOKE bot moved over 100 units: %s\n", AnyBotMoved ? "yes" : "no" );
	printf( "UTW_SMOKE game time: %.3f\n", GameTime );
	printf( "UTW_SMOKE draw calls: complex=%d gouraud=%d tile=%d\n", ComplexCalls, GouraudCalls, TileCalls );
	if( GXDevice )
	{
		FGXTextureCacheStats TextureStats;
		TCHAR TextureLine[512];
		GXDevice->GetTextureCacheStats( TextureStats );
		GXDevice->GetTextureCacheStatsLine( TextureLine );
		printf( "UTW_GXTEX %s\n", appToAnsi(TextureLine) );
		if( !TextureStats.Uploads )
			WiiSmokeSetFailure( Failure, TEXT("GX texture uploads were zero") );
		if( !TextureStats.LightUploads )
			WiiSmokeSetFailure( Failure, TEXT("GX light map uploads were zero") );
		if( TextureStats.BytesUsed>WII_TEXTURE_CACHE_BYTES || TextureStats.PeakBytes>WII_TEXTURE_CACHE_BYTES )
			WiiSmokeSetFailure( Failure, TEXT("GX texture cache exceeded 16 MB") );
	}
	INT Presents = WiiVideoGetPresentedFrames();
	INT Xfb0Presents = WiiVideoGetXfbFrameCount( 0 );
	INT Xfb1Presents = WiiVideoGetXfbFrameCount( 1 );
	printf( "UTW_SMOKE presents: total=%d xfb0=%d xfb1=%d\n", Presents, Xfb0Presents, Xfb1Presents );

	UBOOL HeapOk = 0;
	try
	{
		appWiiMalloc().HeapCheck();
		HeapOk = 1;
	}
	catch( ... )
	{
		HeapOk = 0;
	}
	printf( "UTW_SMOKE heap check: %s\n", HeapOk ? "OK" : "FAIL" );
	appWiiMemLog( *GLog, TEXT("Smoke") );

	if( !EntryLoaded )
		WiiSmokeSetFailure( Failure, TEXT("Entry not loaded") );
	if( !CorrectMap )
		WiiSmokeSetFailure( Failure, TEXT("wrong or missing level map") );
	if( TickCount!=600 )
		WiiSmokeSetFailure( Failure, TEXT("tick count was not 600") );
	if( Presents<TickCount )
		WiiSmokeSetFailure( Failure, TEXT("fewer viewport presents than ticks") );
	if( Abs(Xfb0Presents-Xfb1Presents)>1 )
		WiiSmokeSetFailure( Failure, TEXT("XFB present counts differed by more than one") );
	if( !BotClass )
		WiiSmokeSetFailure( Failure, TEXT("Botpack.Bot class missing") );
	if( AliveBots<4 )
		WiiSmokeSetFailure( Failure, TEXT("fewer than four living bots in the level") );
	if( !AnyBotMoved )
		WiiSmokeSetFailure( Failure, TEXT("no bot moved more than 100 units") );
	if( GameTime<=0.f )
		WiiSmokeSetFailure( Failure, TEXT("game time did not advance") );
	if( (!NullDevice && !GXDevice) || ComplexCalls<=0 || GouraudCalls<=0 || TileCalls<=0 )
		WiiSmokeSetFailure( Failure, TEXT("renderer draw call count was zero") );
	if( !HeapOk )
		WiiSmokeSetFailure( Failure, TEXT("heap check failed") );

	if( Failure )
		printf( "UTW_SMOKE FAIL: %s\n", appToAnsi(Failure) );
	else
		printf( "UTW_SMOKE PASS\n" );
}
#endif

#ifdef UT99WII_RENDER_SMOKE
UBOOL WiiRenderSmokeTick( UEngine* Engine );
#endif

static void MainLoop( UEngine* Engine )
{
	guard(MainLoop);
	check(Engine);

	GIsRunning = 1;
	INT TickCount = 0;
#ifdef WII_PROFILE
	DWORD ProfileFrameNumber = 0;
	WiiProfileBeginFrames( Engine );
#endif
#if !defined(UT99WII_SMOKE_TEST) && !defined(UT99WII_RENDER_SMOKE) && !defined(UT99WII_INPUT_TEST)
	DOUBLE OldTime = appSeconds();
#ifndef UT99WII_AUDIO_TEST
	DOUBLE SecondStartTime = OldTime;
#endif
#endif
#ifdef UT99WII_SMOKE_TEST
	UClass* BotClass = UObject::StaticLoadClass( APawn::StaticClass(), NULL, TEXT("Botpack.Bot"), NULL, LOAD_NoWarn, NULL );
	TArray<FWiiSmokeBot> BotSamples;
	UBOOL AnyBotMoved = 0;
	// A standalone match starts only when the player is ready, and there is no input yet.
	Engine->Client->Viewports(0)->Actor->bReadyToPlay = 1;
#elif defined(UT99WII_INPUT_TEST)
	Engine->Client->Viewports(0)->Actor->bReadyToPlay = 1;
	WiiInputTestInit( Engine );
#elif defined(UT99WII_AUDIO_TEST)
	Engine->Client->Viewports(0)->Actor->bReadyToPlay = 1;
	WiiAudioTestInit( Engine );
#elif defined(UT99WII_NET_TEST)
	WiiNetTestInit( Engine );
#endif
#ifdef UT99WII_PROFILE_RUN
	WiiProfileRunInit( Engine );
#endif

	// URender::DrawWorld swallows the exception, so a critical error must also end the loop.
	while( GIsRunning && !GIsRequestingExit && !GIsCriticalError )
	{
#ifdef WII_PROFILE
		DWORD ProfileFrameStart = appCycles();
#endif
		WiiDrvPump();
		WiiSocketPollNet();

#if defined(UT99WII_SMOKE_TEST) || defined(UT99WII_RENDER_SMOKE) || defined(UT99WII_INPUT_TEST)
		FLOAT DeltaTime = 1.f / 60.f;
#else
		DOUBLE NewTime = appSeconds();
		FLOAT DeltaTime = NewTime - OldTime;
#endif
		Engine->Tick( DeltaTime );

#ifdef UT99WII_PROFILE_RUN
		if( WiiProfileRunTick( Engine ) )
			GIsRequestingExit = 1;
#endif

#ifdef UT99WII_NET_TEST
		if( WiiNetTestTick( Engine ) )
			GIsRequestingExit = 1;
#endif

#ifdef UT99WII_FULL_SMOKE
		WiiFullSmokeTick( Engine );
#endif

#ifdef UT99WII_RENDER_SMOKE
		if( WiiRenderSmokeTick( Engine ) )
			GIsRequestingExit = 1;
		++TickCount;
#elif defined(UT99WII_SMOKE_TEST)
		WiiSmokeObserveBots( CastChecked<UGameEngine>(Engine)->GLevel, BotClass, BotSamples, AnyBotMoved );
		// The GX texture cache needs a moving view; the spectator camera stands still.
		if( Cast<UGXRenderDevice>(Engine->Client->Viewports(0)->RenDev) && BotSamples.Num() )
		{
			APawn* Bot = BotSamples((TickCount/60)%BotSamples.Num()).Pawn;
			Engine->Client->Viewports(0)->Actor->ViewTarget = Bot->bDeleteMe ? NULL : Bot;
		}
		if( ++TickCount>=600 )
			GIsRequestingExit = 1;
#elif defined(UT99WII_INPUT_TEST)
		if( WiiInputTestTick( Engine, TickCount++ ) )
			GIsRequestingExit = 1;
#elif defined(UT99WII_AUDIO_TEST)
		if( WiiAudioTestTick( Engine ) )
			GIsRequestingExit = 1;
		OldTime = NewTime;
		++TickCount;
		FLOAT Sleep = (1.f/60.f) - (FLOAT)(appSeconds()-NewTime);
		appSleep( Max(0.f,Sleep) );
#else
		OldTime = NewTime;
		++TickCount;
		if( OldTime > SecondStartTime + 1.0 )
		{
			Engine->CurrentTickRate = (FLOAT)TickCount / (OldTime-SecondStartTime);
			SecondStartTime = OldTime;
			TickCount = 0;
		}
		FLOAT MaxTickRate = Engine->GetMaxTickRate();
		if( MaxTickRate>0.f )
		{
			FLOAT Delta = (1.f/MaxTickRate) - (appSeconds()-OldTime);
			appSleep( Max(0.f,Delta) );
		}
#endif

#ifdef WII_PROFILE
		WiiProfileFrame( Engine, appCycles()-ProfileFrameStart, ++ProfileFrameNumber );
#endif
	}

	GIsRunning = 0;
#ifdef WII_PROFILE
	WiiProfilePrintSummary();
#endif
	if( GIsCriticalError )
		printf( "GErrorHist: %s\n", GErrorHist );
#ifdef UT99WII_SMOKE_TEST
	RunWiiSmokeChecks( CastChecked<UGameEngine>(Engine), TickCount, BotClass, AnyBotMoved );
#endif
	unguard;
}
#endif

extern "C" { TCHAR GPackageUT99Wii[64] = TEXT("UT99Wii"); }

#ifdef UT99WII_VIDEO_TEST
static void WiiVideoTestVertex( FLOAT X, FLOAT Y, u8 Red, u8 Green, u8 Blue )
{
	GX_Position3f32( X, Y, 0.0f );
	GX_Color4u8( Red, Green, Blue, 255 );
}

static void WiiVideoTestQuad( FLOAT X, FLOAT Y, FLOAT Width, FLOAT Height, u8 Red, u8 Green, u8 Blue )
{
	GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
	WiiVideoTestVertex( X, Y, Red, Green, Blue );
	WiiVideoTestVertex( X + Width, Y, Red, Green, Blue );
	WiiVideoTestVertex( X + Width, Y + Height, Red, Green, Blue );
	WiiVideoTestVertex( X, Y + Height, Red, Green, Blue );
	GX_End();
}

static void WiiVideoTestCircle( FLOAT CenterX, FLOAT CenterY )
{
	const FLOAT Pi = 3.14159265358979323846f;
	GX_Begin( GX_TRIANGLEFAN, GX_VTXFMT0, 66 );
	WiiVideoTestVertex( CenterX, CenterY, 0, 255, 0 );
	for( INT i=0; i<=64; ++i )
	{
		FLOAT Angle = 2.0f * Pi * (FLOAT)i / 64.0f;
		WiiVideoTestVertex( CenterX + cosf(Angle)*160.0f, CenterY + sinf(Angle)*160.0f, 0, 255, 0 );
	}
	GX_End();
}

static void WiiVideoTestDrawFrame( INT Frame, UBOOL VSync )
{
	INT Width = WiiVideoGetLogicalWidth();
	INT Height = WiiVideoGetLogicalHeight();
	WiiVideoBeginFrame( 0.0f, 0.0f, 0.0f );
	WiiVideoTestQuad( 0, 0, Width, Height, 0, 0, 64 );
	WiiVideoTestCircle( Width * 0.5f, Height * 0.5f );
	WiiVideoTestQuad( 40, 40, 100, 100, 255, 0, 0 );
	WiiVideoTestQuad( Frame & 1 ? Width - 148 : Width - 248, 40, 100, 100, 255, 255, 0 );
	WiiVideoTestQuad( 0, 0, Width, 8, 255, 255, 255 );
	WiiVideoTestQuad( 0, Height - 8, Width, 8, 255, 255, 255 );
	WiiVideoTestQuad( 0, 0, 8, Height, 255, 255, 255 );
	WiiVideoTestQuad( Width - 8, 0, 8, Height, 255, 255, 255 );
	WiiVideoPresent( VSync );
}

static UBOOL RunWiiVideoTest()
{
	if( !WiiVideoStart() )
	{
		printf( "UTW_VIDEO FAIL: GX initialization\n" );
		WiiVideoShutdown();
		printf( "UT99Wii: exit\n" );
		return 0;
	}

	INT Width = WiiVideoGetLogicalWidth();
	INT Height = WiiVideoGetLogicalHeight();
	Mtx44 Projection;
	Mtx Identity;
	guOrtho( Projection, 0.0f, (f32)Height, 0.0f, (f32)Width, 0.0f, 1.0f );
	GX_LoadProjectionMtx( Projection, GX_ORTHOGRAPHIC );
	guMtxIdentity( Identity );
	GX_LoadPosMtxImm( Identity, GX_PNMTX0 );
	GX_SetCurrentMtx( GX_PNMTX0 );
	GX_SetCullMode( GX_CULL_NONE );
	GX_SetBlendMode( GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY );
	GX_SetZMode( GX_FALSE, GX_ALWAYS, GX_FALSE );
	GX_SetColorUpdate( GX_TRUE );
	GX_SetNumChans( 1 );
	GX_SetChanCtrl( GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE );
	GX_SetNumTexGens( 0 );
	GX_SetNumTevStages( 1 );
	GX_SetTevOrder( GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0 );
	GX_SetTevColorIn( GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC );
	GX_SetTevAlphaIn( GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA );
	GX_SetTevColorOp( GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV );
	GX_SetTevAlphaOp( GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV );
	GX_ClearVtxDesc();
	GX_SetVtxDesc( GX_VA_POS, GX_DIRECT );
	GX_SetVtxDesc( GX_VA_CLR0, GX_DIRECT );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0 );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0 );

	u64 Start = gettime();
	for( INT i=0; i<120; ++i )
		WiiVideoTestDrawFrame( i, 1 );
	unsigned long VSyncMs = (unsigned long)ticks_to_millisecs( gettime() - Start );

	Start = gettime();
	for( INT i=0; i<120; ++i )
		WiiVideoTestDrawFrame( i, 0 );
	unsigned long NoVSyncMs = (unsigned long)ticks_to_millisecs( gettime() - Start );

	WiiVideoSetSafeArea( 8 );
	for( INT i=0; i<60; ++i )
		WiiVideoTestDrawFrame( i, 1 );
	WiiVideoSetSafeArea( 0 );
	for( INT i=0; i<60; ++i )
		WiiVideoTestDrawFrame( i, 1 );

	INT Frames = WiiVideoGetPresentedFrames();
	INT Xfb0 = WiiVideoGetXfbFrameCount( 0 );
	INT Xfb1 = WiiVideoGetXfbFrameCount( 1 );
	INT Difference = Abs( Xfb0 - Xfb1 );
	INT ExpectedMs = 120000 / WiiVideoGetRefreshRate();
	INT CountsOk = Frames == 360 && Xfb0 + Xfb1 == Frames && Difference <= 1;
	INT TimingOk = VSyncMs >= ExpectedMs * 9 / 10 && VSyncMs <= ExpectedMs * 11 / 10;
	printf( "UTW_VIDEO frames=%d xfb0=%d xfb1=%d vsync_ms=%lu novsync_ms=%lu\n",
		Frames, Xfb0, Xfb1, VSyncMs, NoVSyncMs );
	if( !CountsOk )
		printf( "UTW_VIDEO FAIL: frame or XFB counts\n" );
	else if( !TimingOk )
		printf( "UTW_VIDEO FAIL: vsync duration\n" );
	else
		printf( "UTW_VIDEO PASS\n" );
	WiiVideoShutdown();
	printf( "UT99Wii: exit\n" );
	return CountsOk && TimingOk;
}
#endif

int main( int Argc, char** Argv )
{
	appWiiStackPaint();
	if( !appWiiMemInit() )
	{
		printf( "UT99Wii: memory arenas could not be initialized\n" );
#ifdef UT99WII_PROFILE_RUN
		printf( "UTW_PROF FAIL: memory_init\nUT99Wii: exit\n" );
#endif
		return 1;
	}
	if( !WiiVideoInit() )
	{
#ifdef UT99WII_DRAW_TEST
		printf( "UTW_DRAW FAIL: video initialization\nUTW_DRAW FAIL\nUT99Wii: exit\n" );
#else
		printf( "UT99Wii: video initialization failed\n" );
#endif
#ifdef UT99WII_PROFILE_RUN
		printf( "UTW_PROF FAIL: video_init\nUT99Wii: exit\n" );
#endif
		return 1;
	}

#ifdef UT99WII_VIDEO_TEST
	SYS_STDIO_Report( true );
	printf( "%s\n", WiiVideoGetStatusLine( 1, 0 ) );
	return RunWiiVideoTest() ? 0 : 1;
#elif defined(UT99WII_TEX_TEST)
	SYS_STDIO_Report( true );
	printf( "%s\n", WiiVideoGetStatusLine( 1, 0 ) );
	if( !WiiVideoStart() )
	{
		printf( "UTW_TEX FAIL: GX initialization\nUT99Wii: exit\n" );
		WiiVideoShutdown();
		return 1;
	}
	UBOOL HasDataRoot = WiiDrvInit( Argc, Argv );
	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = GIsGuarded = 1;
	UBOOL TextureTestOk = 0;
	FFileManagerWii FileManager;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	try
	{
		if( !HasDataRoot )
			printf( "UTW_TEX FAIL: mount and data root\n" );
		else if( !SetWiiLogFilename() )
			printf( "UTW_TEX FAIL: log filename bounds\n" );
		else if( !WiiDrvPrepareInis() )
			printf( "UTW_TEX FAIL: ini defaults\n" );
		else
		{
			appInit( TEXT("UT99Wii"), TEXT("INI=UnrealTournament.ini USERINI=User.ini"),
				&appWiiMalloc(), WiiEngineLog(), &Error, &Warn, &FileManager, FConfigCacheIni::Factory, 0 );
			UObject::SetLanguage( TEXT("int") );
			GIsEditor = 0;
			GIsClient = GIsServer = GIsScriptable = 1;
			GLazyLoad = 1;
			TextureTestOk = RunWiiTextureTest();
		}
	}
	catch( ... )
	{
		printf( "UTW_TEX FAIL: unexpected exception: %s\n", GErrorHist );
	}
	printf( TextureTestOk ? "UTW_TEX PASS\n" : "UTW_TEX FAIL\n" );
	WiiDrvShutdown( &WiiLogFile );
	return TextureTestOk ? 0 : 1;
#elif defined(UT99WII_DRAW_TEST)
	SYS_STDIO_Report( true );
	printf( "%s\n", WiiVideoGetStatusLine( 1, 0 ) );
	if( !WiiVideoStart() )
	{
		printf( "UTW_DRAW FAIL: GX initialization\nUTW_DRAW FAIL\nUT99Wii: exit\n" );
		WiiVideoShutdown();
		return 1;
	}
	UBOOL HasDataRoot = WiiDrvInit( Argc, Argv );
	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = GIsGuarded = 1;
	UBOOL DrawTestOk = 0;
	UBOOL DrawTestStarted = 0;
	FFileManagerWii FileManager;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	try
	{
		if( !HasDataRoot )
			printf( "UTW_DRAW FAIL: mount and data root\n" );
		else if( !SetWiiLogFilename() )
			printf( "UTW_DRAW FAIL: log filename bounds\n" );
		else if( !WiiDrvPrepareInis() )
			printf( "UTW_DRAW FAIL: ini defaults\n" );
		else
		{
			appInit( TEXT("UT99Wii"), TEXT("INI=UnrealTournament.ini USERINI=User.ini"),
				&appWiiMalloc(), WiiEngineLog(), &Error, &Warn, &FileManager, FConfigCacheIni::Factory, 0 );
			UObject::SetLanguage( TEXT("int") );
			GIsEditor = 0;
			GIsClient = GIsServer = GIsScriptable = 1;
			GLazyLoad = 1;
			DrawTestStarted = 1;
			DrawTestOk = RunWiiDrawTest();
		}
	}
	catch( ... )
	{
		printf( "UTW_DRAW FAIL: unexpected exception: %s\n", GErrorHist );
	}
	if( !DrawTestStarted || !DrawTestOk )
		printf( "UTW_DRAW FAIL\n" );
	else
		printf( "UTW_DRAW PASS\n" );
	WiiDrvShutdown( &WiiLogFile );
	return DrawTestOk ? 0 : 1;
#elif defined(UT99WII_DRV_TEST)
	SYS_STDIO_Report( true );
	UBOOL HasDataRoot = WiiDrvInit( Argc, Argv );
	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = GIsGuarded = 1;
	const TCHAR* Failure = NULL;
	FFileManagerWii FileManager;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	try
	{
		if( !HasDataRoot )
			Failure = TEXT("mount and data root");
		else if( !SetWiiLogFilename() )
			Failure = TEXT("log filename bounds");
		else if( !WiiDrvPrepareInis() )
			Failure = TEXT("ini defaults");
		else
		{
			appInit( TEXT("UT99Wii"), TEXT("INI=UnrealTournament.ini USERINI=User.ini"),
				&appWiiMalloc(), WiiEngineLog(), &Error, &Warn, &FileManager, FConfigCacheIni::Factory, 0 );
			Failure = RunWiiDrvSelfTests( FileManager );
		}
	}
	catch( ... )
	{
		Failure = TEXT("unexpected exception");
		printf( "UTW_DRV_TEST exception: %s\n", GErrorHist );
	}
	if( Failure )
		printf( "UTW_DRV_TEST FAIL: %s\n", appToAnsi(Failure) );
	else
		printf( "UTW_DRV_TEST PASS\n" );
	WiiDrvShutdown( &WiiLogFile );
#elif defined(UT99WII_MEM_TEST)
	RunMemoryBudgetTest();
	while( 1 )
		VIDEO_WaitVSync();
#elif defined(UT99WII_ENDIAN_DUMP)
	RunEndianDump();
	while( 1 )
		VIDEO_WaitVSync();
#else
	FOutputDeviceStdout BootLog;
	FFileManagerWii FileManager;
	FOutputDeviceAnsiError Error;
	FFeedbackContextAnsi Warn;
	appWiiMemLog( BootLog, TEXT("Boot") );
#if defined(UT99WII_SMOKE_TEST) || defined(UT99WII_RENDER_SMOKE) || defined(UT99WII_FULL_SMOKE) || defined(UT99WII_INPUT_TEST) || defined(UT99WII_AUDIO_TEST) || defined(UT99WII_NET_TEST) || defined(UT99WII_SETTINGS_TEST) || defined(UT99WII_PROFILE_RUN)
	// Headless Dolphin has no screen, so send the engine log to its OSReport UART.
	SYS_STDIO_Report( true );
#endif
	UBOOL HasDataRoot = WiiDrvInit( Argc, Argv );
	if( !HasDataRoot )
	{
		printf( "Data root missing. Copy the UT data (System/Core.u) next to boot.dol, or to a folder up to 3 levels deep on SD or USB.\nPress HOME to exit\n" );
#if defined(UT99WII_SMOKE_TEST) || defined(UT99WII_RENDER_SMOKE) || defined(UT99WII_FULL_SMOKE) || defined(UT99WII_INPUT_TEST) || defined(UT99WII_AUDIO_TEST) || defined(UT99WII_NET_TEST) || defined(UT99WII_SETTINGS_TEST) || defined(UT99WII_PROFILE_RUN)
	#ifdef UT99WII_NET_TEST
		printf( "UTW_NET FAIL missing_data_root\n" );
	#elif defined(UT99WII_PROFILE_RUN)
		printf( "UTW_PROF FAIL: missing_data_root\n" );
	#elif defined(UT99WII_RENDER_SMOKE)
		printf( "UTW_RENDER FAIL: missing data root\n" );
	#elif defined(UT99WII_FULL_SMOKE)
		printf( "UTW_FULL FAIL: missing data root\n" );
	#elif defined(UT99WII_INPUT_TEST)
		printf( "UTW_INPUT FAIL: missing data root\n" );
	#elif defined(UT99WII_SETTINGS_TEST)
		printf( "UTW_SETTINGS FAIL: missing data root\n" );
	#elif defined(UT99WII_AUDIO_TEST)
		printf( "UTW_AUDIO FAIL missing_data_root 0\n" );
	#else
		printf( "UTW_SMOKE FAIL: missing data root\n" );
	#endif
		WiiDrvShutdown( &WiiLogFile );
		return 1;
#else
		while( !GIsRequestingExit )
		{
			WiiDrvPump();
			VIDEO_WaitVSync();
		}
		WiiDrvShutdown( &WiiLogFile );
		return 0;
#endif
	}

	appStrcpy( GModule, TEXT("UT99Wii") );
	GIsStarted = 1;
	GIsGuarded = 1;
	GIsClient = 1;
	if( !SetWiiLogFilename() )
	{
		printf( "UT99Wii: log path exceeds the Wii path limit\n" );
#ifdef UT99WII_PROFILE_RUN
		printf( "UTW_PROF FAIL: log_path\n" );
#endif
		WiiDrvShutdown( &WiiLogFile );
		return 1;
	}

#if defined(UT99WII_NET_TEST)
	const TCHAR* CommandLine = WiiNetTestStartupCommandLine();
#elif defined(UT99WII_SMOKE_TEST) || defined(UT99WII_INPUT_TEST) || defined(UT99WII_AUDIO_TEST)
	const TCHAR* CommandLine = TEXT("DM-Deck16][?Game=Botpack.DeathMatchPlus?TimeLimit=0?FragLimit=0 INI=UnrealTournament.ini USERINI=User.ini");
#else
	// The engine reads a first token with no dash as the map URL.
#ifdef UT99WII_PROFILE_RUN
	const TCHAR* CommandLine = WiiProfileRunStartupCommandLine();
#else
	const TCHAR* CommandLine = TEXT("-INI=UnrealTournament.ini -USERINI=User.ini");
#endif
#endif

	UEngine* Engine = NULL;
	try
	{
		if( !WiiDrvPrepareInis() )
		{
#ifdef UT99WII_SETTINGS_TEST
			printf( "UTW_SETTINGS FAIL: ini defaults\n" );
#elif defined(UT99WII_INPUT_TEST)
			printf( "UTW_INPUT FAIL: ini defaults\n" );
#elif defined(UT99WII_AUDIO_TEST)
			printf( "UTW_AUDIO FAIL ini_defaults 0\n" );
#elif defined(UT99WII_NET_TEST)
			printf( "UTW_NET FAIL ini_defaults\n" );
#elif defined(UT99WII_RENDER_SMOKE)
			printf( "UTW_RENDER FAIL: ini defaults\n" );
#elif defined(UT99WII_FULL_SMOKE)
			WiiFullSmokeSetFailure( TEXT("ini defaults") );
#elif defined(UT99WII_PROFILE_RUN)
			printf( "UTW_PROF FAIL: ini_defaults\n" );
#else
			printf( "UTW_SMOKE FAIL: ini defaults\n" );
#endif
		}
		else
		{
		appInit( TEXT("UT99Wii"), CommandLine, &appWiiMalloc(), WiiEngineLog(), &Error, &Warn,
			&FileManager, FConfigCacheIni::Factory, 1 );
		GIsServer = GIsClient = GIsScriptable = 1;
		GIsEditor = 0;
		GLazyLoad = 1;
#ifdef WII_PROFILE
		WiiProfileStartup();
		GProfileStarted = 1;
#endif
#ifdef UT99WII_SETTINGS_TEST
		if( !WiiSettingsTestRun() )
			printf( "UTW_SETTINGS FAIL: phase checks\n" );
#else
		Engine = InitWiiEngine();
		if( Engine )
			MainLoop( Engine );
		else
			appErrorf( TEXT("Wii engine initialization failed.") );
#endif
		}
	}
	catch( ... )
	{
		GIsRunning = 0;
		GIsCriticalError = 1;
		if( !GErrorHist[0] )
			appStrcpy( GErrorHist, TEXT("Unknown Wii startup error.") );
		printf( "GErrorHist: %s\n", GErrorHist );
#ifdef UT99WII_SMOKE_TEST
		printf( "UTW_SMOKE FAIL: engine startup or tick error\n" );
#endif
#ifdef UT99WII_RENDER_SMOKE
		printf( "UTW_RENDER FAIL: engine startup or tick error\n" );
#endif
#ifdef UT99WII_FULL_SMOKE
		WiiFullSmokeSetFailure( TEXT("startup exception") );
#endif
#ifdef UT99WII_INPUT_TEST
		printf( "UTW_INPUT FAIL: engine startup or tick error\n" );
#endif
#ifdef UT99WII_AUDIO_TEST
		printf( "UTW_AUDIO FAIL engine_startup_or_tick 0\n" );
#endif
#ifdef UT99WII_NET_TEST
		printf( "UTW_NET FAIL engine_startup_or_tick\n" );
#endif
#ifdef UT99WII_SETTINGS_TEST
		printf( "UTW_SETTINGS FAIL: startup exception\n" );
#endif
	}
#ifdef WII_PROFILE
	if( GProfileStarted )
		WiiProfilePrintSummary();
#endif
#ifdef UT99WII_PROFILE_RUN
	WiiProfileRunFinish();
#endif
#ifdef UT99WII_FULL_SMOKE
	WiiFullSmokeFinish( Engine );
#endif
	WiiDrvShutdown( &WiiLogFile );
#endif
}
