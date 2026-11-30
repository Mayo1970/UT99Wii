// Host side of the UTW-8 endian test: dumps packages on little-endian x86 for a diff against the Wii.
#include "Core.h"
#include "FMallocAnsi.h"
#include "FOutputDeviceStdout.h"
#include "FOutputDeviceAnsiError.h"
#include "FFeedbackContextAnsi.h"
#include "FFileManagerLinux.h"
#include "FConfigCacheIni.h"
#include "UnEndianDump.h"
#include "UnEndianDumpEngine.h"
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

extern void appRenderEndianDumpSelfTest( FOutputDevice& Out );

static void RunEndianDumpSelfTests( FOutputDevice& Out )
{
	appDumpEngineEndianSelfTest( Out );
	appRenderEndianDumpSelfTest( Out );
}

extern "C" { TCHAR GPackageEndianDump[64] = TEXT("EndianDump"); }

FMallocAnsi Malloc;
FOutputDeviceStdout Log;
FOutputDeviceAnsiError Error;
FFeedbackContextAnsi Warn;
FFileManagerLinux FileManager;

// Static UClass destructors crash after a bare return, so skip teardown in this one-shot tool.
static int ExitDump( int Code )
{
	fflush( stdout );
	fflush( stderr );
	_exit( Code );
}

// EndianDump <SystemDir> <OutFile> <Package>...
int main( int argc, char* argv[] )
{
	if( argc < 4 )
	{
		fprintf( stderr, "usage: EndianDump <SystemDir> <OutFile> <Package>...\n" );
		return 2;
	}
	// appInit changes the working directory to the executable's, so resolve SystemDir first.
	ANSICHAR SystemDir[PATH_MAX];
	if( !realpath( argv[1], SystemDir ) )
	{
		fprintf( stderr, "UTW_ENDIAN_DUMP FAIL: cannot find %s\n", argv[1] );
		return 1;
	}
	appStrcpy( GModule, TEXT("EndianDump") );
	GIsStarted = GIsGuarded = 1;
	try
	{
		appInit( TEXT("EndianDump"), TEXT(""), &Malloc, &Log, &Error, &Warn,
			&FileManager, FConfigCacheIni::Factory, 0 );
		appSetEndianDumpCallbacks( appDumpEngineBulkObject, RunEndianDumpSelfTests );
		UObject::SetLanguage( TEXT("int") );
		GIsClient = GIsServer = GIsEditor = GIsScriptable = 1;
		if( !FileManager.SetDefaultDirectory( appFromAnsi(SystemDir) ) )
		{
			fprintf( stderr, "UTW_ENDIAN_DUMP FAIL: cannot enter %s\n", SystemDir );
			return 1;
		}
		TArray<FString> Names;
		for( INT i=3; i<argc; i++ )
			new(Names)FString( appFromAnsi(argv[i]) );
		TArray<const TCHAR*> Files;
		for( INT i=0; i<Names.Num(); i++ )
			Files.AddItem( *Names(i) );
		UBOOL Ok = appEndianDumpPackages( &Files(0), Files.Num(), appFromAnsi(argv[2]) );
		printf( Ok ? "UTW_ENDIAN_DUMP DONE\n" : "UTW_ENDIAN_DUMP FAIL\n" );
		return ExitDump( Ok ? 0 : 1 );
	}
	catch( ... )
	{
		fprintf( stderr, "UTW_ENDIAN_DUMP FAIL: %s\n", GErrorHist );
		return ExitDump( 1 );
	}
}
