#include "WiiDrv.h"
#include "WiiVideo.h"
#include "WiiUSBInput.h"
#include "WiiAudio.h"
#include "FOutputDeviceFile.h"

#include <fat.h>
#include <ogc/disc_io.h>
#include <ogc/system.h>
#include <ogc/usbstorage.h>
#include <sdcard/wiisd_io.h>
#include <wiidrc/wiidrc.h>
#include <wiiuse/wpad.h>
#include <ogc/pad.h>
#include <ogc/ipc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

IMPLEMENT_PACKAGE(WiiDrv);

static volatile UBOOL GPowerLatched = 0;
static volatile UBOOL GResetLatched = 0;
static volatile UBOOL GHomeLatched = 0;
static UBOOL GSDMounted = 0;
static DWORD GPadMask = 0;
static UBOOL GUSBMounted = 0;
static UBOOL GUSBTried = 0;
static char GDataRoot[1024] = "";

void WiiDrvLatchPower()
{
	GPowerLatched = 1;
}

void WiiDrvLatchReset()
{
	GResetLatched = 1;
}

void WiiDrvLatchHome()
{
	GHomeLatched = 1;
}

#ifdef UT99WII_DRV_TEST
void WiiDrvClearLatchesForTest()
{
	GPowerLatched = GResetLatched = GHomeLatched = 0;
}
#endif

static void PowerCallback()
{
	WiiDrvLatchPower();
}

static void ResetCallback( u32 Irq, void* Context )
{
	WiiDrvLatchReset();
}

static void WPADPowerCallback( s32 Channel )
{
	(void)Channel;
	WiiDrvLatchPower();
}

static DISC_INTERFACE GSDCounted;
static DISC_INTERFACE GUSBCounted;
static DWORD GDiscReadCalls = 0;
static DWORD GDiscReadSectors = 0;
static u64 GDiscReadTicks = 0;

static bool CountedRead( FN_MEDIUM_READSECTORS Read, sec_t Sector, sec_t Count, void* Buffer )
{
	DWORD Start = appCycles();
	bool Ok = Read( Sector, Count, Buffer );
	GDiscReadTicks += (DWORD)(appCycles()-Start);
	++GDiscReadCalls;
	GDiscReadSectors += Count;
	return Ok;
}

static bool SDRead( sec_t Sector, sec_t Count, void* Buffer )
{
	return CountedRead( __io_wiisd.readSectors, Sector, Count, Buffer );
}

static bool USBRead( sec_t Sector, sec_t Count, void* Buffer )
{
	return CountedRead( __io_usbstorage.readSectors, Sector, Count, Buffer );
}

void WiiDrvDiscReadStats( DWORD& Calls, DWORD& Sectors, FLOAT& Ms )
{
	Calls = GDiscReadCalls;
	Sectors = GDiscReadSectors;
	Ms = (FLOAT)((DOUBLE)GDiscReadTicks * GSecondsPerCycle * 1000.0);
}

static UBOOL MountDevice( const char* Name, const DISC_INTERFACE* Interface, INT Attempts )
{
	for( INT Attempt=0; Attempt<Attempts && !GPowerLatched && !GResetLatched; ++Attempt )
	{
		if( Attempt )
			usleep( 150000 );
		// libfat reads whole cache pages: 8 KB pages fit the reader's small random fills (UTW-41 counts).
		if( dvmProbeMountDiscIface( Name, Interface, 16, 16 ) )
			return 1;
	}
	return 0;
}

static UBOOL MountSD()
{
	if( !GSDMounted )
	{
		GSDCounted = __io_wiisd;
		GSDCounted.readSectors = SDRead;
		GSDMounted = MountDevice( "sd", &GSDCounted, 1 );
	}
	return GSDMounted;
}

static UBOOL MountUSB()
{
	if( !GUSBMounted && !GUSBTried )
	{
		// USB drives can take a few seconds to spin up: about 3 s of retries.
		GUSBTried = 1;
		GUSBCounted = __io_usbstorage;
		GUSBCounted.readSectors = USBRead;
		GUSBMounted = MountDevice( "usb", &GUSBCounted, 20 );
	}
	return GUSBMounted;
}

static UBOOL IsDataRoot( const char* Root )
{
	char CorePath[1100];
	struct stat Info;
	int Written = snprintf( CorePath, sizeof(CorePath), "%sSystem/Core.u", Root );
	return Written >= 0 && (size_t)Written < sizeof(CorePath) && stat( CorePath, &Info ) == 0 && !S_ISDIR(Info.st_mode);
}

static UBOOL GetDolDirectory( INT Argc, char** Argv, char* Root, size_t RootSize )
{
	if( Argc <= 0 || !Argv || !Argv[0] )
		return 0;
	const char* Arg = Argv[0];
	if( strncasecmp( Arg, "sd:/", 4 ) && strncasecmp( Arg, "usb:/", 5 ) )
		return 0;
	size_t Length = strlen( Arg );
	if( Length >= RootSize )
		return 0;
	memcpy( Root, Arg, Length + 1 );
	char* Slash = strrchr( Root, '/' );
	if( !Slash || Slash < Root + 3 )
		return 0;
	Slash[1] = 0;
	return 1;
}

static UBOOL SelectRoot( const char* Candidate )
{
	char SystemDirectory[1024];
	int Written = snprintf( SystemDirectory, sizeof(SystemDirectory), "%sSystem/", Candidate );
	if( Written < 0 || (size_t)Written >= sizeof(SystemDirectory) || !IsDataRoot(Candidate) )
		return 0;
	if( !appSetBaseDir( SystemDirectory ) )
		return 0;
	size_t RootLength = strlen( Candidate );
	if( RootLength >= sizeof(GDataRoot) )
		return 0;
	memcpy( GDataRoot, Candidate, RootLength + 1 );
	printf( "UT99Wii data root: %s\n", GDataRoot );
	return 1;
}

// Breadth-first, so the shallowest copy wins; the caps keep a full drive from slowing the boot.
static UBOOL SearchRoot( const char* Drive )
{
	enum { MaxDirs = 256, MaxPath = 256, MaxDepth = 3 };
	char (*Queue)[MaxPath] = (char(*)[MaxPath])malloc( MaxDirs * MaxPath );
	BYTE* Depth = (BYTE*)malloc( MaxDirs );
	UBOOL Found = 0;
	INT Head = 0, Tail = 0;
	if( Queue && Depth && strlen(Drive) < MaxPath )
	{
		strcpy( Queue[Tail], Drive );
		Depth[Tail++] = 0;
	}
	while( Head<Tail && !Found )
	{
		const char* Dir = Queue[Head];
		BYTE Level = Depth[Head++];
		if( SelectRoot(Dir) )
		{
			Found = 1;
			break;
		}
		if( Level >= MaxDepth )
			continue;
		DIR* Handle = opendir( Dir );
		if( !Handle )
			continue;
		struct dirent* Entry;
		while( Tail<MaxDirs && (Entry = readdir(Handle)) != NULL )
		{
			if( Entry->d_name[0] == '.' )
				continue;
			char Path[MaxPath];
			int Written = snprintf( Path, sizeof(Path) - 1, "%s%s", Dir, Entry->d_name );
			if( Written < 0 || Written >= MaxPath - 1 )
				continue;
			UBOOL IsDir = Entry->d_type == DT_DIR;
			if( Entry->d_type == DT_UNKNOWN )
			{
				struct stat Info;
				IsDir = stat( Path, &Info ) == 0 && S_ISDIR(Info.st_mode);
			}
			if( !IsDir )
				continue;
			Path[Written] = '/';
			Path[Written + 1] = 0;
			strcpy( Queue[Tail], Path );
			Depth[Tail++] = (BYTE)(Level + 1);
		}
		closedir( Handle );
	}
	free( Queue );
	free( Depth );
	return Found;
}

extern void WiiSocketStartNet();
extern void WiiSocketShutdownNet();

// Real hardware has no /dev/dolphin.
static UBOOL RunningInDolphin()
{
	s32 Fd = IOS_Open( "/dev/dolphin", IPC_OPEN_NONE );
	if( Fd<0 )
		return 0;
	IOS_Close( Fd );
	return 1;
}

// Also the forced exit: the engine state can be broken, so nothing is flushed here.
static void ReturnToLoader()
{
	WiiSocketShutdownNet();
	fflush( NULL );
	WiiAudioStopDMA();
	WiiDrvUnmount();
	WiiVideoShutdown();
	WPAD_Shutdown();
	printf( "UT99Wii: exit\n" );
	if( GPowerLatched )
		SYS_ResetSystem( SYS_POWEROFF, 0, 0 );
	// Dolphin -e has no loader stub, so _exit runs into stale memory and its SD writes are lost.
	// Its STM power-off is an async clean stop that flushes them: wait for it here.
	if( RunningInDolphin() )
	{
		fflush( stdout );
		SYS_ResetSystem( SYS_POWEROFF, 0, 0 );
		for( ;; )
			asm volatile( "" );
	}
	fflush( stdout );
	// exit() would close leaked files on the unmounted drive, so skip the stdio cleanup.
	_exit( 0 );
}

static UBOOL WiiDrvInitStorage( INT Argc, char** Argv )
{
	guard(WiiDrvInitStorage);
	SYS_SetPowerCallback( PowerCallback );
	SYS_SetResetCallback( ResetCallback );
	GWiiForceExit = ReturnToLoader;
	WPAD_Init();
	PAD_Init();
	// Fails (no-op) on a Wii or plain vWii: the GamePad needs a Wii U VC inject.
	WiiDRC_Init();
	WPAD_SetPowerButtonCallback( WPADPowerCallback );

	char DolRoot[1024];
	UBOOL HasDolRoot = GetDolDirectory( Argc, Argv, DolRoot, sizeof(DolRoot) );
	UBOOL DolOnUSB = HasDolRoot && !strncasecmp( DolRoot, "usb:/", 5 );
	MountSD();
	if( DolOnUSB )
		MountUSB();

	if( HasDolRoot && !strncasecmp( DolRoot, "sd:/", 4 ) && GSDMounted && SelectRoot(DolRoot) )
		return 1;
	if( HasDolRoot && DolOnUSB && GUSBMounted && SelectRoot(DolRoot) )
		return 1;
	if( GSDMounted && SearchRoot("sd:/") )
		return 1;
	if( (GUSBMounted || MountUSB()) && SearchRoot("usb:/") )
		return 1;
	printf( "UT99Wii: no data root found; expected System/Core.u\n" );
	return 0;
	unguard;
}

UBOOL WiiDrvInit( INT Argc, char** Argv )
{
	guard(WiiDrvInit);
	UBOOL Result = WiiDrvInitStorage( Argc, Argv );
	// The network starts after the USB input, the order that ioQuake3-wii runs on hardware.
	if( Result )
	{
		WiiUSBInputInit();
		WiiSocketStartNet();
	}
	return Result;
	unguard;
}

const char* WiiDrvDataRoot()
{
	return GDataRoot[0] ? GDataRoot : NULL;
}

void WiiDrvPump()
{
	WPAD_ScanPads();
	GPadMask = PAD_ScanPads();
	if( WiiDRC_ScanPads() && ((WiiDRC_ButtonsDown() & WIIDRC_BUTTON_HOME) || WiiDRC_ShutdownRequested()) )
		WiiDrvLatchHome();
	for( s32 Channel=0; Channel<4; ++Channel )
	{
		u32 Expansion;
		if( WPAD_Probe(Channel,&Expansion)==WPAD_ERR_NONE && WPAD_Data(Channel)
		&& (WPAD_ButtonsDown(Channel) & (WPAD_BUTTON_HOME|WPAD_CLASSIC_BUTTON_HOME)) )
			WiiDrvLatchHome();
	}
	for( s32 Channel=0; Channel<4; ++Channel )
	{
		if( !(GPadMask & (1u<<Channel)) )
			continue;
		u32 Buttons = PAD_ButtonsHeld(Channel);
		if( (Buttons & (PAD_BUTTON_START|PAD_TRIGGER_Z)) == (PAD_BUTTON_START|PAD_TRIGGER_Z) )
			WiiDrvLatchHome();
	}
	if( GPowerLatched || GResetLatched || GHomeLatched )
		GIsRequestingExit = 1;
}

DWORD WiiDrvGetPadMask()
{
	return GPadMask;
}

void WiiDrvUnmount()
{
	if( GUSBMounted )
		fatUnmount( "usb:" );
	if( GSDMounted )
		fatUnmount( "sd:" );
	GUSBMounted = GSDMounted = 0;
}

void WiiDrvShutdown( FOutputDeviceFile* LogFile )
{
	if( GConfig )
	{
		if( !GIsCriticalError )
			appPreExit();
		GIsGuarded = 0;
		// appExit also writes the changed inis.
		appExit();
#ifdef UT99WII_DRV_TEST
		GMalloc->HeapCheck();
#endif
	}
	if( LogFile && LogFile->LogAr )
	{
		delete LogFile->LogAr;
		LogFile->LogAr = NULL;
	}
	// Dolphin's hot reset (no loader stub) resumes right after this call; spin there, not in the next function.
	void (*volatile Finish)() = ReturnToLoader;
	Finish();
	for( ;; )
		asm volatile( "" );
}
