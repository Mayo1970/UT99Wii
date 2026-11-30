#include "Core.h"

#include <gccore.h>
#include <ogc/console.h>
#include <ogc/pad.h>
#include <wiiuse/wpad.h>
#include <stdlib.h>
#include <stdio.h>
#include "FOutputDeviceStdout.h"
#include "FMallocWii.h"
#if defined(UT99WII_ENDIAN_DUMP) || defined(UT99WII_MEM_TEST)
#include <fat.h>
#include "FFileManagerLinux.h"
#include "Engine.h"
#include "FConfigCacheIni.h"
#include "FOutputDeviceAnsiError.h"
#include "FFeedbackContextAnsi.h"
#endif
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
	FFileManagerLinux FileManager;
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
	FFileManagerLinux FileManager;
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

extern "C" { TCHAR GPackageUT99Wii[64] = TEXT("UT99Wii"); }

int main()
{
	appWiiStackPaint();
	if( !appWiiMemInit() )
	{
		printf( "UT99Wii: memory arenas could not be initialized\n" );
		return 1;
	}
	VIDEO_Init();
	GXRModeObj* rmode = VIDEO_GetPreferredMode(NULL);
	void* xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	if (!xfb)
		return 1;

	console_init(xfb, 20, 20, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * VI_DISPLAY_PIX_SZ);
	VIDEO_Configure(rmode);
	VIDEO_SetNextFramebuffer(xfb);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (rmode->viTVMode & VI_NON_INTERLACE)
		VIDEO_WaitVSync();

#ifdef UT99WII_MEM_TEST
	RunMemoryBudgetTest();
	while( 1 )
		VIDEO_WaitVSync();
#elif defined(UT99WII_ENDIAN_DUMP)
	RunEndianDump();
	while( 1 )
		VIDEO_WaitVSync();
#endif

	FOutputDeviceStdout BootLog;
	appWiiMemLog( BootLog, TEXT("Boot") );

	WPAD_Init();
	PAD_Init();

	printf("UT99Wii\nEngine version: %d\nPress HOME to exit\n", ENGINE_VERSION);

	for (;;)
	{
		WPAD_ScanPads();
		PAD_ScanPads();
		if ((WPAD_ButtonsDown(WPAD_CHAN_0) & WPAD_BUTTON_HOME) ||
			(PAD_ButtonsDown(0) & PAD_BUTTON_START))
			exit(0);
		VIDEO_WaitVSync();
	}
}
