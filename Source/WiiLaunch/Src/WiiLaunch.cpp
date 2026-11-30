#include "Core.h"

#include <gccore.h>
#include <ogc/console.h>
#include <ogc/pad.h>
#include <wiiuse/wpad.h>
#include <stdlib.h>
#include <stdio.h>
#ifdef UT99WII_ENDIAN_DUMP
#include <fat.h>
#include "FFileManagerLinux.h"
#include "FMallocAnsi.h"
#include "FConfigCacheIni.h"
#include "FOutputDeviceStdout.h"
#include "FOutputDeviceAnsiError.h"
#include "FFeedbackContextAnsi.h"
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
	FMallocAnsi Malloc;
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

extern "C" { TCHAR GPackageUT99Wii[64] = TEXT("UT99Wii"); }

int main()
{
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

#ifdef UT99WII_ENDIAN_DUMP
	RunEndianDump();
	while( 1 )
		VIDEO_WaitVSync();
#endif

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
