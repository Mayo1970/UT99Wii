#include "Core.h"
#include "Engine.h"
#include "UnCon.h"
#include "WiiDrv.h"
#include "WiiInput.h"

#include <wiiuse/wpad.h>
#include <ogc/pad.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

enum EWiiInputTestStage
{
	INPUT_WAITING,
	INPUT_WPAD_FIRE0,
	INPUT_WPAD_FIRE1,
	INPUT_WPAD_FIRE2,
	INPUT_WPAD_FIRE3,
	INPUT_WPAD_ALT,
	INPUT_WPAD_NEXT,
	INPUT_WPAD_PREV,
	INPUT_WPAD_SCORES,
	INPUT_WPAD_TALK,
	INPUT_WPAD_EXTRA1,
	INPUT_WPAD_EXTRA2,
	INPUT_WPAD_EXTRA3,
	INPUT_NUNCHUK_JUMP,
	INPUT_NUNCHUK_CROUCH,
	INPUT_CLASSIC_FIRE,
	INPUT_CLASSIC_REMOTE_FIRE,
	INPUT_CLASSIC_ALT,
	INPUT_CLASSIC_JUMP,
	INPUT_CLASSIC_CROUCH,
	INPUT_CLASSIC_NEXT,
	INPUT_CLASSIC_PREV,
	INPUT_CLASSIC_SCORES,
	INPUT_CLASSIC_TALK,
	INPUT_CLASSIC_EXTRA1,
	INPUT_CLASSIC_EXTRA2,
	INPUT_CLASSIC_EXTRA3,
	INPUT_CLASSIC_EXTRA4,
	INPUT_CLASSIC_EXTRA5,
	INPUT_PAD_FIRE0,
	INPUT_PAD_FIRE1,
	INPUT_PAD_FIRE2,
	INPUT_PAD_FIRE3,
	INPUT_PAD_ALT,
	INPUT_PAD_JUMP,
	INPUT_PAD_CROUCH,
	INPUT_PAD_NEXT,
	INPUT_PAD_PREV,
	INPUT_PAD_SCORES,
	INPUT_PAD_TALK,
	INPUT_PAD_EXTRA1,
	INPUT_PAD_EXTRA2,
	INPUT_PAD_EXTRA3,
	INPUT_NUNCHUK_HALF,
	INPUT_NUNCHUK_FULL,
	INPUT_CLASSIC_RIGHT_HALF,
	INPUT_CLASSIC_RIGHT_FULL,
	INPUT_CLASSIC_UP,
	INPUT_PAD_RIGHT_HALF,
	INPUT_PAD_RIGHT_FULL,
	INPUT_PAD_UP,
	INPUT_IR_CENTER,
	INPUT_IR_RIGHT,
	INPUT_IR_LOST,
	INPUT_IR_FIRST_OFFSCREEN,
	INPUT_IR_INVERT,
	INPUT_SET_DEADZONE,
	INPUT_DEADZONE_EDGE,
	INPUT_IR_TURN,
	INPUT_IR_STOP,
	INPUT_MENU_OPEN,
	INPUT_MENU_CENTER,
	INPUT_MENU_SWEEP,
	INPUT_MENU_GC_STICK,
	INPUT_MENU_REBIND,
	INPUT_MENU_REBIND_END,
	INPUT_MENU_CLICK,
	INPUT_MENU_CLOSE,
	INPUT_GAME_CLEAR,
	INPUT_UNPLUG_WPAD_HELD,
	INPUT_UNPLUG_WPAD_GONE,
	INPUT_NUNCHUK_HELD,
	INPUT_NUNCHUK_GONE,
	INPUT_UNPLUG_PAD_HELD,
	INPUT_UNPLUG_PAD_GONE,
	INPUT_FINISHED
};

static FWiiRawPads GInputTestRaw;
static EWiiInputTestStage GInputTestStage = INPUT_WAITING;
static INT GInputTestAge = 0;
static INT GInputTestGap = 0;
static FVector GInputTestWalkStart;
static FLOAT GInputTestPeakSpeed = 0.f;
static INT GInputTestFailures = 0;
static FLOAT GInputTestHalfMoveSpeed = 0.f;
static INT GInputTestHalfClassicYaw = 0;
static INT GInputTestHalfPadYaw = 0;
static INT GInputTestClassicHalfDelta = 0;
static INT GInputTestPadHalfDelta = 0;
static INT GInputTestStageStartYaw = 0;
static INT GInputTestStageStartPitch = 0;
static INT GInputTestIRBaseYaw = 0;
static FLOAT GInputTestMenuMouseX = 0.f;
static UBOOL GInputTestInvertBefore = 0;

static void WiiInputTestCheck( const char* Name, UBOOL Passed, const char* Detail )
{
	if( Passed )
		printf( "UTW_INPUT ok %s\n", Name );
	else
	{
		++GInputTestFailures;
		printf( "UTW_INPUT FAIL %s: %s\n", Name, Detail );
	}
}

static void WiiInputTestSetWpad( INT Channel, INT Expansion, DWORD Held )
{
	GInputTestRaw.Wiimote[Channel].Connected = 1;
	GInputTestRaw.Wiimote[Channel].Expansion = Expansion;
	GInputTestRaw.Wiimote[Channel].Held = Held;
}

static void WiiInputTestSetPad( INT Channel, _WORD Held )
{
	GInputTestRaw.PAD[Channel].Connected = 1;
	GInputTestRaw.PAD[Channel].Held = Held;
}

static APlayerPawn* WiiInputTestActor( UEngine* Engine )
{
	return Engine && Engine->Client && Engine->Client->Viewports.Num() ? Engine->Client->Viewports(0)->Actor : NULL;
}

static UViewport* WiiInputTestViewport( UEngine* Engine )
{
	return Engine && Engine->Client && Engine->Client->Viewports.Num() ? Engine->Client->Viewports(0) : NULL;
}

static FLOAT WiiInputTestConsoleFloat( UConsole* Console, const TCHAR* Name )
{
	if( !Console )
		return 0.f;
	for( TFieldIterator<UFloatProperty> It(Console->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
			return *(FLOAT*)((BYTE*)Console+It->Offset);
	return 0.f;
}

static FLOAT WiiInputTestMouseScale( UConsole* Console )
{
	if( !Console )
		return 1.f;
	for( TFieldIterator<UFloatProperty> It(Console->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),TEXT("MouseScale"))==0 )
		{
			FLOAT Value = *(FLOAT*)((BYTE*)Console+It->Offset);
			return Value>0.01f && Value==Value ? Value : 1.f;
		}
	return 1.f;
}

static UBOOL WiiInputTestIsMenu( UConsole* Console )
{
	if( !Console || !Console->GetStateFrame() || !Console->GetStateFrame()->StateNode )
		return 0;
	const TCHAR* Name = Console->GetStateFrame()->StateNode->GetName();
	return appStricmp(Name,TEXT("UWindow"))==0
		|| appStricmp(Name,TEXT("Menuing"))==0
		|| appStricmp(Name,TEXT("EndMenuing"))==0
		|| appStricmp(Name,TEXT("MenuTyping"))==0
		|| appStricmp(Name,TEXT("KeyMenuing"))==0;
}

static UBOOL WiiInputTestIsState( UConsole* Console, const TCHAR* State )
{
	return Console && Console->GetStateFrame() && Console->GetStateFrame()->StateNode
		&& appStricmp(Console->GetStateFrame()->StateNode->GetName(),State)==0;
}

static INT WiiInputTestRotDelta( INT Before, INT After )
{
	INT Delta = (After-Before)&65535;
	return Delta>32767 ? Delta-65536 : Delta;
}

static void WiiInputTestSetInvert( APlayerPawn* Actor, UBOOL Value )
{
	if( !Actor )
		return;
	for( TFieldIterator<UBoolProperty> It(Actor->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),TEXT("bInvertMouse"))==0 )
		{
			BITFIELD* Flags = (BITFIELD*)((BYTE*)Actor+It->Offset);
			if( Value ) *Flags |= It->BitMask;
			else *Flags &= ~It->BitMask;
			return;
		}
}

static UBOOL WiiInputTestReady( APlayerPawn* Actor )
{
	return Actor && Actor->Physics==PHYS_Walking && Actor->GetStateFrame() && Actor->GetStateFrame()->StateNode
		&& appStricmp(Actor->GetStateFrame()->StateNode->GetName(),TEXT("PlayerWalking"))==0;
}

// Stands in for the Customize Controls page while it waits for a key.
static void WiiInputTestSetPolling( UBOOL Value )
{
	static UObject* Window = NULL;
	if( !Window )
	{
		UClass* Class = UObject::StaticLoadClass( UObject::StaticClass(), NULL, TEXT("UMenu.UMenuCustomizeClientWindow"), NULL, LOAD_NoFail, NULL );
		Window = UObject::StaticConstructObject( Class );
	}
	for( TFieldIterator<UBoolProperty> It(Window->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),TEXT("bPolling"))==0 )
		{
			BITFIELD* Flags = (BITFIELD*)((BYTE*)Window+It->Offset);
			*Flags = Value ? *Flags|It->BitMask : *Flags&~It->BitMask;
		}
}

static void WiiInputTestPureChecks()
{
	FWiiRawPads Raw;
	FWiiPadFrame Frame;
	appMemzero( &Raw, sizeof(Raw) );
	WiiInputTestSetWpad( 0, WII_EXP_NUNCHUK, WPAD_NUNCHUK_BUTTON_C );
	WiiInputTestSetPad( 0, PAD_BUTTON_A );
	WiiInputMerge( GInputTestRaw, Frame );
	WiiInputTestCheck( "all pads merge buttons", (Frame.GameButtons&WII_GAME_JUMP)!=0, "WPAD and PAD buttons did not merge" );
	appMemzero( &GInputTestRaw, sizeof(GInputTestRaw) );

	Raw.Wiimote[0].Connected = 1;
	Raw.Wiimote[0].Expansion = WII_EXP_NONE;
	Raw.Wiimote[0].IRSmoothValid = 1;
	Raw.Wiimote[0].IRSX = 512.f;
	Raw.Wiimote[0].IRSY = 384.f;
	WiiInputMerge( Raw, Frame );
	WiiInputTestCheck( "smooth IR conversion", Frame.IRValid && fabsf(Frame.IRX-320.f)<0.01f && fabsf(Frame.IRY-240.f)<0.01f, "smooth IR did not convert to 640x480 centre" );

	Raw.Wiimote[0].IRSX = 512.f;
	Raw.Wiimote[0].IRSY = 384.f;
	Raw.Wiimote[0].IRAspect = WIIUSE_ASPECT_16_9;
	WiiInputMerge( Raw, Frame );
	WiiInputTestCheck( "smooth widescreen conversion", Frame.IRValid && fabsf(Frame.IRX-320.f)<0.01f && fabsf(Frame.IRY-240.f)<0.01f, "16:9 smooth IR conversion used incorrect camera bounds" );

	appMemzero( &Raw, sizeof(Raw) );
	Raw.Wiimote[0].Connected = 1;
	Raw.Wiimote[0].Expansion = WII_EXP_NUNCHUK;
	Raw.Wiimote[0].NunchukMag = 0.8f;
	Raw.Wiimote[0].NunchukAng = (FLOAT)NAN;
	WiiInputMerge( Raw, Frame );
	WiiInputTestCheck( "NaN-safe stick", Frame.MoveX==0.f && Frame.MoveY==0.f, "NaN angle produced movement" );

	INT AppliedYaw = 0, AppliedPitch = 0, Yaw = 0, Pitch = 0;
	WiiInputApplyIRRotation( 1000, 0, 0.25f, 0.f, 50.f, 30.f, 0, AppliedYaw, AppliedPitch, Yaw, Pitch );
	WiiInputTestCheck( "IR yaw layer", abs(WiiInputTestRotDelta(1000,Yaw)-2275)<=1, "right pointer did not apply 50*nx degrees" );
	INT OffsetYaw = Yaw;
	WiiInputApplyIRRotation( OffsetYaw, Pitch, 0.f, 0.f, 50.f, 30.f, 0, AppliedYaw, AppliedPitch, Yaw, Pitch );
	WiiInputTestCheck( "IR lost offset removal", Yaw==1000, "lost IR did not remove the applied yaw offset" );

	AppliedYaw = AppliedPitch = 0;
	WiiInputApplyIRRotation( 0, 0, 0.f, -0.25f, 50.f, 30.f, 0, AppliedYaw, AppliedPitch, Yaw, Pitch );
	WiiInputTestCheck( "IR pitch up", WiiInputTestRotDelta(0,Pitch)>0, "upward pointer did not add positive pitch" );
	AppliedYaw = AppliedPitch = 0;
	WiiInputApplyIRRotation( 0, 0, 0.f, -0.25f, 50.f, 30.f, 1, AppliedYaw, AppliedPitch, Yaw, Pitch );
	WiiInputTestCheck( "IR invert pitch", WiiInputTestRotDelta(0,Pitch)<0, "invert did not flip the pitch offset" );

	WiiInputTestCheck( "IR dead zone", WiiInputScaleIRMouseDelta(60.f,80.f,0.15f,25.f)==0 && WiiInputScaleIRMouseDelta(81.f,80.f,0.15f,25.f)==12, "IR mouse delta did not respect the dead zone" );
}

static void WiiInputTestConfigureStage( UEngine* Engine, EWiiInputTestStage Stage )
{
	appMemzero( &GInputTestRaw, sizeof(GInputTestRaw) );
	GInputTestAge = 0;
	GInputTestPeakSpeed = 0.f;
	WiiInputTestClearEvents();
	APlayerPawn* Actor = WiiInputTestActor( Engine );
	if( Actor )
	{
		// The same start keeps both walks off the walls; the pitch limit hides a pitch up.
		if( Stage==INPUT_NUNCHUK_HALF || Stage==INPUT_NUNCHUK_FULL )
		{
			if( Stage==INPUT_NUNCHUK_HALF )
				GInputTestWalkStart = Actor->Location;
			else
				Actor->GetLevel()->FarMoveActor( Actor, GInputTestWalkStart );
			Actor->Velocity = FVector(0,0,0);
		}
		if( Stage==INPUT_CLASSIC_UP || Stage==INPUT_PAD_UP || Stage==INPUT_IR_CENTER )
			Actor->ViewRotation.Pitch = 0;
		GInputTestStageStartYaw = Actor->ViewRotation.Yaw;
		GInputTestStageStartPitch = Actor->ViewRotation.Pitch;
		if( Stage==INPUT_IR_CENTER || Stage==INPUT_IR_RIGHT ) GInputTestIRBaseYaw = Actor->ViewRotation.Yaw;
		if( Stage==INPUT_MENU_SWEEP || Stage==INPUT_MENU_GC_STICK )
			GInputTestMenuMouseX = WiiInputTestConsoleFloat(WiiInputTestViewport(Engine)->Console,TEXT("MouseX"));
	}

	switch( Stage )
	{
		case INPUT_WPAD_FIRE0: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_B); break;
		case INPUT_WPAD_FIRE1: WiiInputTestSetWpad(1,WII_EXP_NONE,WPAD_BUTTON_B); break;
		case INPUT_WPAD_FIRE2: WiiInputTestSetWpad(2,WII_EXP_NONE,WPAD_BUTTON_B); break;
		case INPUT_WPAD_FIRE3: WiiInputTestSetWpad(3,WII_EXP_NONE,WPAD_BUTTON_B); break;
		case INPUT_WPAD_ALT: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_A); break;
		case INPUT_WPAD_NEXT: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_RIGHT); break;
		case INPUT_WPAD_PREV: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_LEFT); break;
		case INPUT_WPAD_SCORES: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_MINUS); break;
		case INPUT_WPAD_TALK: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_DOWN); break;
		case INPUT_WPAD_EXTRA1: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_UP); break;
		case INPUT_WPAD_EXTRA2: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_1); break;
		case INPUT_WPAD_EXTRA3: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_2); break;
		case INPUT_NUNCHUK_JUMP: WiiInputTestSetWpad(0,WII_EXP_NUNCHUK,WPAD_NUNCHUK_BUTTON_C); break;
		case INPUT_NUNCHUK_CROUCH: WiiInputTestSetWpad(0,WII_EXP_NUNCHUK,WPAD_NUNCHUK_BUTTON_Z); break;
		case INPUT_CLASSIC_FIRE: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_ZR); break;
		case INPUT_CLASSIC_REMOTE_FIRE: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_BUTTON_B); break;
		case INPUT_CLASSIC_ALT: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_ZL); break;
		case INPUT_CLASSIC_JUMP: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_B); break;
		case INPUT_CLASSIC_CROUCH: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_A); break;
		case INPUT_CLASSIC_NEXT: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_FULL_R); break;
		case INPUT_CLASSIC_PREV: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_FULL_L); break;
		case INPUT_CLASSIC_SCORES: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_MINUS); break;
		case INPUT_CLASSIC_TALK: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_X); break;
		case INPUT_CLASSIC_EXTRA1: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_Y); break;
		case INPUT_CLASSIC_EXTRA2: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_UP); break;
		case INPUT_CLASSIC_EXTRA3: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_DOWN); break;
		case INPUT_CLASSIC_EXTRA4: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_LEFT); break;
		case INPUT_CLASSIC_EXTRA5: WiiInputTestSetWpad(0,WII_EXP_CLASSIC,WPAD_CLASSIC_BUTTON_RIGHT); break;
		case INPUT_PAD_FIRE0: case INPUT_PAD_FIRE1: case INPUT_PAD_FIRE2: case INPUT_PAD_FIRE3:
			WiiInputTestSetPad( Stage-INPUT_PAD_FIRE0, 0 );
			GInputTestRaw.PAD[Stage-INPUT_PAD_FIRE0].TriggerR = 150;
			break;
		case INPUT_PAD_ALT: WiiInputTestSetPad(0,0); GInputTestRaw.PAD[0].TriggerL=150; break;
		case INPUT_PAD_JUMP: WiiInputTestSetPad(0,PAD_BUTTON_A); break;
		case INPUT_PAD_CROUCH: WiiInputTestSetPad(0,PAD_BUTTON_B); break;
		case INPUT_PAD_NEXT: WiiInputTestSetPad(0,PAD_TRIGGER_Z); break;
		case INPUT_PAD_PREV: WiiInputTestSetPad(0,PAD_BUTTON_LEFT); break;
		case INPUT_PAD_SCORES: WiiInputTestSetPad(0,PAD_BUTTON_DOWN); break;
		case INPUT_PAD_TALK: WiiInputTestSetPad(0,PAD_BUTTON_UP); break;
		case INPUT_PAD_EXTRA1: WiiInputTestSetPad(0,PAD_BUTTON_X); break;
		case INPUT_PAD_EXTRA2: WiiInputTestSetPad(0,PAD_BUTTON_Y); break;
		case INPUT_PAD_EXTRA3: WiiInputTestSetPad(0,PAD_BUTTON_RIGHT); break;
		case INPUT_NUNCHUK_HALF:
			WiiInputTestSetWpad(0,WII_EXP_NUNCHUK,0);
			GInputTestRaw.Wiimote[0].NunchukMag = 0.35f;
			GInputTestRaw.Wiimote[0].NunchukAng = 0.f;
			break;
		case INPUT_NUNCHUK_FULL:
			WiiInputTestSetWpad(0,WII_EXP_NUNCHUK,0);
			GInputTestRaw.Wiimote[0].NunchukMag = 1.f;
			GInputTestRaw.Wiimote[0].NunchukAng = 0.f;
			break;
		case INPUT_CLASSIC_RIGHT_HALF:
			WiiInputTestSetWpad(0,WII_EXP_CLASSIC,0);
			GInputTestRaw.Wiimote[0].ClassicRightMag = 0.575f;
			GInputTestRaw.Wiimote[0].ClassicRightAng = 90.f;
			break;
		case INPUT_CLASSIC_RIGHT_FULL:
			WiiInputTestSetWpad(0,WII_EXP_CLASSIC,0);
			GInputTestRaw.Wiimote[0].ClassicRightMag = 1.f;
			GInputTestRaw.Wiimote[0].ClassicRightAng = 90.f;
			break;
		case INPUT_CLASSIC_UP:
			WiiInputTestSetWpad(0,WII_EXP_CLASSIC,0);
			GInputTestRaw.Wiimote[0].ClassicRightMag = 1.f;
			GInputTestRaw.Wiimote[0].ClassicRightAng = 0.f;
			break;
		case INPUT_PAD_RIGHT_HALF: WiiInputTestSetPad(0,0); GInputTestRaw.PAD[0].SubStickX=40; break;
		case INPUT_PAD_RIGHT_FULL: WiiInputTestSetPad(0,0); GInputTestRaw.PAD[0].SubStickX=64; break;
		case INPUT_PAD_UP: WiiInputTestSetPad(0,0); GInputTestRaw.PAD[0].SubStickY=64; break;
		case INPUT_IR_CENTER:
		case INPUT_IR_RIGHT:
		case INPUT_IR_LOST:
		case INPUT_IR_INVERT:
		case INPUT_DEADZONE_EDGE:
		case INPUT_IR_TURN:
		case INPUT_IR_STOP:
			WiiInputTestSetWpad(0,WII_EXP_NONE,0);
			if( Stage!=INPUT_IR_LOST )
			{
				GInputTestRaw.Wiimote[0].IRValid = 1;
				GInputTestRaw.Wiimote[0].IRX = Stage==INPUT_IR_RIGHT ? 400.f : Stage==INPUT_DEADZONE_EDGE ? 380.f : Stage==INPUT_IR_TURN ? 480.f : 320.f;
				GInputTestRaw.Wiimote[0].IRY = Stage==INPUT_IR_INVERT || Stage==INPUT_IR_STOP ? 160.f : 240.f;
			}
			break;
		case INPUT_IR_FIRST_OFFSCREEN:
			WiiInputTestSetWpad(0,WII_EXP_NONE,0);
			GInputTestRaw.Wiimote[0].IRSmoothValid = 1;
			break;
		case INPUT_MENU_OPEN: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_PLUS); break;
		case INPUT_MENU_CENTER:
		case INPUT_MENU_SWEEP:
			WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_PLUS);
			GInputTestRaw.Wiimote[0].IRValid = 1;
			GInputTestRaw.Wiimote[0].IRX = Stage==INPUT_MENU_SWEEP ? 420.f : 320.f;
			GInputTestRaw.Wiimote[0].IRY = 240.f;
			break;
		case INPUT_MENU_GC_STICK:
			WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_PLUS);
			GInputTestRaw.Wiimote[0].IRValid = 1;
			GInputTestRaw.Wiimote[0].IRX = 420.f;
			GInputTestRaw.Wiimote[0].IRY = 240.f;
			WiiInputTestSetPad(0,0);
			GInputTestRaw.PAD[0].SubStickX = 64;
			break;
		case INPUT_MENU_REBIND:
		case INPUT_MENU_REBIND_END:
			WiiInputTestSetPolling( Stage==INPUT_MENU_REBIND );
			WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_PLUS|WPAD_BUTTON_B);
			break;
		case INPUT_MENU_CLICK:
			WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_PLUS|WPAD_BUTTON_A);
			GInputTestRaw.Wiimote[0].IRValid = 1;
			GInputTestRaw.Wiimote[0].IRX = 420.f;
			GInputTestRaw.Wiimote[0].IRY = 240.f;
			break;
		case INPUT_MENU_CLOSE:
			WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_A|WPAD_BUTTON_B);
			break;
		case INPUT_UNPLUG_WPAD_HELD: WiiInputTestSetWpad(0,WII_EXP_NONE,WPAD_BUTTON_B); break;
		case INPUT_NUNCHUK_HELD: WiiInputTestSetWpad(0,WII_EXP_NUNCHUK,WPAD_NUNCHUK_BUTTON_C); break;
		case INPUT_UNPLUG_PAD_HELD: WiiInputTestSetPad(0,PAD_TRIGGER_R); GInputTestRaw.PAD[0].TriggerR=150; break;
		case INPUT_NUNCHUK_GONE: WiiInputTestSetWpad(0,WII_EXP_NONE,0); break;
		default: break;
	}
	if( Stage==INPUT_IR_INVERT && Actor )
	{
		for( TFieldIterator<UBoolProperty> It(Actor->GetClass()); It; ++It )
			if( appStricmp(It->GetName(),TEXT("bInvertMouse"))==0 )
			{
				GInputTestInvertBefore = (*(BITFIELD*)((BYTE*)Actor+It->Offset)&It->BitMask)!=0;
				WiiInputTestSetInvert( Actor, 1 );
				break;
			}
	}
	WiiInputSetTestOverride( &GInputTestRaw );
}

static INT WiiInputTestFrames( EWiiInputTestStage Stage )
{
	if( Stage==INPUT_IR_TURN || Stage==INPUT_IR_STOP ) return 30;
	if( Stage==INPUT_NUNCHUK_HALF || Stage==INPUT_NUNCHUK_FULL ) return 120;
	if( Stage==INPUT_CLASSIC_RIGHT_HALF || Stage==INPUT_CLASSIC_RIGHT_FULL || Stage==INPUT_CLASSIC_UP
	|| Stage==INPUT_PAD_RIGHT_HALF || Stage==INPUT_PAD_RIGHT_FULL || Stage==INPUT_PAD_UP ) return 60;
	return 3;
}

static void WiiInputTestCheckStage( UEngine* Engine, EWiiInputTestStage Stage )
{
	APlayerPawn* Actor = WiiInputTestActor( Engine );
	UViewport* Viewport = WiiInputTestViewport( Engine );
	UInput* Input = Viewport ? Viewport->Input : NULL;
	const char* Name = "stage without a check";
	UBOOL Passed = 1;
	const char* Detail = "expected input state was absent";
	INT Key = IK_None;
	UBOOL WantFire = 0, WantAlt = 0, WantDuck = 0;

	switch( Stage )
	{
		case INPUT_WPAD_FIRE0: case INPUT_WPAD_FIRE1: case INPUT_WPAD_FIRE2: case INPUT_WPAD_FIRE3:
		case INPUT_CLASSIC_FIRE: case INPUT_CLASSIC_REMOTE_FIRE: case INPUT_PAD_FIRE0: case INPUT_PAD_FIRE1: case INPUT_PAD_FIRE2: case INPUT_PAD_FIRE3:
			Name = "Fire reaches player"; WantFire = 1; Key = IK_Joy1; break;
		case INPUT_WPAD_ALT: case INPUT_CLASSIC_ALT: case INPUT_PAD_ALT:
			Name = "AltFire reaches player"; WantAlt = 1; Key = IK_Joy2; break;
		case INPUT_NUNCHUK_JUMP: case INPUT_CLASSIC_JUMP: case INPUT_PAD_JUMP:
			Name = "Jump reaches Joy3"; Key = IK_Joy3; break;
		case INPUT_NUNCHUK_CROUCH: case INPUT_CLASSIC_CROUCH: case INPUT_PAD_CROUCH:
			Name = "Crouch reaches player"; WantDuck = 1; Key = IK_Joy4; break;
		case INPUT_WPAD_NEXT: case INPUT_CLASSIC_NEXT: case INPUT_PAD_NEXT: Name = "Next weapon reaches Joy5"; Key = IK_Joy5; break;
		case INPUT_WPAD_PREV: case INPUT_CLASSIC_PREV: case INPUT_PAD_PREV: Name = "Previous weapon reaches Joy6"; Key = IK_Joy6; break;
		case INPUT_WPAD_SCORES: case INPUT_CLASSIC_SCORES: case INPUT_PAD_SCORES: Name = "Scores reaches Joy7"; Key = IK_Joy7; break;
		case INPUT_WPAD_TALK: case INPUT_CLASSIC_TALK: case INPUT_PAD_TALK:
			Name = "Talk opens the typing line";
			Passed = WiiInputTestWasSent(IK_Joy8,IST_Press) && WiiInputTestIsState(Viewport ? Viewport->Console : NULL,TEXT("Typing"));
			break;
		case INPUT_WPAD_EXTRA1: case INPUT_CLASSIC_EXTRA1: case INPUT_PAD_EXTRA1: Name = "Extra1 reaches Joy9"; Key = IK_Joy9; break;
		case INPUT_WPAD_EXTRA2: case INPUT_CLASSIC_EXTRA2: case INPUT_PAD_EXTRA2: Name = "Extra2 reaches Joy10"; Key = IK_Joy10; break;
		case INPUT_WPAD_EXTRA3: case INPUT_CLASSIC_EXTRA3: case INPUT_PAD_EXTRA3: Name = "Extra3 reaches Joy11"; Key = IK_Joy11; break;
		case INPUT_CLASSIC_EXTRA4: Name = "Classic Extra4 reaches Joy12"; Key = IK_Joy12; break;
		case INPUT_CLASSIC_EXTRA5: Name = "Classic Extra5 reaches Joy13"; Key = IK_Joy13; break;
		case INPUT_NUNCHUK_HALF:
			Name = "Nunchuk half tilt speed";
			GInputTestHalfMoveSpeed = GInputTestPeakSpeed;
			printf( "UTW_INPUT half tilt speed %f\n", GInputTestPeakSpeed );
			Passed = GInputTestHalfMoveSpeed>80.f && GInputTestHalfMoveSpeed<150.f;
			Detail = "0.28 of the top speed expected";
			break;
		case INPUT_NUNCHUK_FULL:
			Name = "Nunchuk full tilt speed";
			printf( "UTW_INPUT full tilt speed %f\n", GInputTestPeakSpeed );
			Passed = GInputTestPeakSpeed>350.f;
			Detail = "full tilt did not reach the top speed";
			break;
		case INPUT_CLASSIC_RIGHT_HALF:
			GInputTestHalfClassicYaw = Actor ? WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw) : 0;
			GInputTestClassicHalfDelta = GInputTestHalfClassicYaw;
			Name = "Classic right half tilt yaw";
			Passed = GInputTestHalfClassicYaw>0;
			Detail = "Classic right stick did not turn yaw right";
			break;
		case INPUT_CLASSIC_RIGHT_FULL:
			Name = "Classic right full tilt yaw";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)>GInputTestClassicHalfDelta;
			Detail = "Classic full tilt did not turn yaw faster than half tilt";
			break;
		case INPUT_CLASSIC_UP:
			Name = "Classic right stick pitch up";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartPitch,Actor->ViewRotation.Pitch)>0;
			Detail = "Classic right stick did not pitch up";
			break;
		case INPUT_PAD_RIGHT_HALF:
			GInputTestHalfPadYaw = Actor ? WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw) : 0;
			GInputTestPadHalfDelta = GInputTestHalfPadYaw;
			Name = "GameCube half tilt yaw";
			Passed = GInputTestHalfPadYaw>0;
			Detail = "GameCube C-stick did not turn yaw right";
			break;
		case INPUT_PAD_RIGHT_FULL:
			Name = "GameCube full tilt yaw";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)>GInputTestPadHalfDelta;
			Detail = "GameCube full tilt did not turn yaw faster than half tilt";
			break;
		case INPUT_PAD_UP:
			Name = "GameCube C-stick pitch up";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartPitch,Actor->ViewRotation.Pitch)>0;
			Detail = "GameCube C-stick did not pitch up";
			break;
		case INPUT_IR_CENTER:
			Name = "IR centre";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)==0;
			Detail = "IR centre changed yaw";
			break;
		case INPUT_IR_RIGHT:
			Name = "IR right offset";
			Passed = Actor && WiiInputTestRotDelta(GInputTestIRBaseYaw,Actor->ViewRotation.Yaw)==2275;
			Detail = "IR right offset did not reach 50*nx degrees";
			break;
		case INPUT_IR_LOST:
			Name = "IR lost offset removal";
			Passed = Actor && WiiInputTestRotDelta(GInputTestIRBaseYaw,Actor->ViewRotation.Yaw)==0;
			Detail = "IR loss did not remove the runtime yaw offset";
			break;
		case INPUT_IR_FIRST_OFFSCREEN:
			Name = "IR off the screen before the first hit";
			Passed = Actor && WiiInputTestRotDelta(GInputTestIRBaseYaw,Actor->ViewRotation.Yaw)==0;
			Detail = "a pointer that never was on the screen turned the view";
			break;
		case INPUT_IR_INVERT:
			Name = "IR invert pitch";
			Passed = Actor && WiiInputTestRotDelta(GInputTestStageStartPitch,Actor->ViewRotation.Pitch)<0;
			Detail = "inverted upward pointer did not pitch down";
			WiiInputTestSetInvert( Actor, GInputTestInvertBefore );
			break;
		case INPUT_SET_DEADZONE:
			Name = "console setting updates input config";
			Passed = ((UWiiInput*)UWiiInput::StaticClass()->GetDefaultObject())->IRDeadZone==80.f;
			Detail = "set WiiDrv.WiiInput IRDeadZone 80 did not change the default object";
			break;
		case INPUT_DEADZONE_EDGE:
			Name = "configured IR dead zone";
			Passed = !WiiInputTestWasSent(IK_MouseX,IST_Axis) && !WiiInputTestWasSent(IK_MouseY,IST_Axis);
			Detail = "pointer inside IRDeadZone sent a game mouse axis";
			break;
		case INPUT_IR_TURN:
			// 24 counts of 0.11 degree a frame, plus the 15.6 degrees that the edge stage did not have.
			{
				FLOAT Degrees = Actor ? WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)*360.f/65536.f : 0.f;
				printf( "UTW_INPUT turn %f degrees\n", Degrees );
				Passed = Degrees>70.f && Degrees<105.f;
			}
			Name = "IR turn speed";
			Detail = "pointer past the dead zone did not turn at the model speed";
			break;
		case INPUT_IR_STOP:
			Name = "IR yaw stops while pitch turns";
			Passed = Actor && abs(WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)+4551)<150;
			Detail = "the yaw kept turning with the pointer back in the dead zone";
			break;
		case INPUT_MENU_OPEN:
			Name = "Plus opens UWindow";
			Passed = WiiInputTestIsMenu(Viewport ? Viewport->Console : NULL);
			Detail = "Plus did not enter a menu state";
			break;
		case INPUT_MENU_SWEEP:
			Name = "IR sweep moves menu cursor";
			{
				UConsole* Console = Viewport ? Viewport->Console : NULL;
				FLOAT Scale = WiiInputTestMouseScale(Console);
				FLOAT Wanted = Viewport ? 100.f*((FLOAT)Viewport->SizeX/640.f) : 0.f;
				FLOAT MouseX = WiiInputTestConsoleFloat(Console,TEXT("MouseX"));
				Passed = Viewport && Console && WiiInputTestWasSent(IK_MouseX,IST_Axis)
					&& fabsf(WiiInputTestLastDelta(IK_MouseX,IST_Axis)-Wanted/Scale)<0.1f
					&& fabsf((MouseX-GInputTestMenuMouseX)-Wanted)<0.1f;
			}
			Detail = "IR cursor delta was not scaled to viewport width and MouseScale";
			break;
		case INPUT_MENU_GC_STICK:
			Name = "GameCube stick moves menu cursor";
			Passed = Viewport && Viewport->Console && WiiInputTestWasSent(IK_MouseX,IST_Axis) && WiiInputTestLastDelta(IK_MouseX,IST_Axis)>0.f
				&& WiiInputTestConsoleFloat(Viewport->Console,TEXT("MouseX"))>GInputTestMenuMouseX;
			Detail = "GameCube stick did not move the cursor";
			break;
		case INPUT_MENU_REBIND:
			Name = "rebind page gets the game key";
			Passed = WiiInputTestWasSent(IK_Joy1,IST_Press) && WiiInputTestWasSent(IK_Joy1,IST_Release)
				&& !WiiInputTestWasSent(IK_Escape,IST_Press);
			Detail = "B did not arrive as Joy1 only";
			break;
		case INPUT_MENU_REBIND_END:
			Name = "rebound button stays silent until released";
			Passed = !WiiInputTestWasSent(IK_Escape,IST_Press) && WiiInputTestIsMenu(Viewport ? Viewport->Console : NULL);
			Detail = "the held B closed the menu";
			break;
		case INPUT_MENU_CLICK:
			Name = "A sends LeftMouse";
			Passed = WiiInputTestWasSent(IK_LeftMouse,IST_Press);
			Detail = "menu A did not send a LeftMouse press";
			break;
		case INPUT_MENU_CLOSE:
			Name = "B closes menu and held A is suppressed";
			Passed = Actor && Input && Viewport && !WiiInputTestIsMenu(Viewport->Console) && !Actor->bFire && !Actor->bAltFire
				&& !Input->KeyDown(IK_Joy1) && !Input->KeyDown(IK_Joy2);
			Detail = "menu close left the held button active or the menu open";
			break;
		case INPUT_GAME_CLEAR:
			Name = "menu button release stays clear";
			Passed = Actor && !Actor->bFire && !Actor->bAltFire;
			Detail = "suppressed menu buttons reached gameplay";
			break;
		case INPUT_UNPLUG_WPAD_HELD:
			Name = "WPAD fire held before unplug";
			Passed = Actor && Input && Actor->bFire && Input->KeyDown(IK_Joy1);
			Detail = "WPAD fire did not reach the player";
			break;
		case INPUT_UNPLUG_WPAD_GONE:
			Name = "WPAD unplug releases fire";
			Passed = Actor && Input && !Actor->bFire && !Input->KeyDown(IK_Joy1);
			Detail = "WPAD unplug left Fire or Joy1 held";
			break;
		case INPUT_NUNCHUK_HELD:
			Name = "Nunchuk jump held";
			Passed = Input && Input->KeyDown(IK_Joy3);
			Detail = "Nunchuk C did not hold Joy3";
			break;
		case INPUT_NUNCHUK_GONE:
			Name = "Nunchuk removal releases jump";
			Passed = Input && !Input->KeyDown(IK_Joy3);
			Detail = "Nunchuk removal left Joy3 held";
			break;
		case INPUT_UNPLUG_PAD_HELD:
			Name = "PAD fire held before unplug";
			Passed = Actor && Input && Actor->bFire && Input->KeyDown(IK_Joy1);
			Detail = "PAD trigger did not reach the player";
			break;
		case INPUT_UNPLUG_PAD_GONE:
			Name = "PAD unplug releases fire";
			Passed = Actor && Input && !Actor->bFire && !Input->KeyDown(IK_Joy1);
			Detail = "PAD unplug left Fire or Joy1 held";
			break;
		default:
			if( Key!=IK_None )
				Passed = Input && Input->KeyDown(Key);
			break;
	}

	if( WantFire ) Passed = Actor && Actor->bFire && Input && Input->KeyDown(Key);
	if( WantAlt ) Passed = Actor && Actor->bAltFire && Input && Input->KeyDown(Key);
	if( WantDuck ) Passed = Actor && Actor->bDuck && Input && Input->KeyDown(Key);
	if( Key!=IK_None && !WantFire && !WantAlt && !WantDuck && Stage<INPUT_NUNCHUK_HALF
	&& Stage!=INPUT_MENU_OPEN && Stage!=INPUT_MENU_CENTER && Stage!=INPUT_MENU_SWEEP && Stage!=INPUT_MENU_GC_STICK
	&& Stage!=INPUT_MENU_CLICK && Stage!=INPUT_MENU_CLOSE )
		Passed = Input && Input->KeyDown(Key);
	WiiInputTestCheck( Name, Passed, Detail );
}

void WiiInputTestInit( UEngine* Engine )
{
	guard(WiiInputTestInit);
	GInputTestFailures = 0;
	GInputTestStage = INPUT_WAITING;
	appMemzero( &GInputTestRaw, sizeof(GInputTestRaw) );
	WiiInputSetTestOverride( &GInputTestRaw );
	WiiInputTestPureChecks();
	Engine->Exec( TEXT("set WiiDrv.WiiInput IRDeadZone 1000"), *GLog );
	UViewport* Viewport = WiiInputTestViewport( Engine );
	UInput* Input = Viewport ? Viewport->Input : NULL;
	static const INT Keys[8] = { IK_Joy1, IK_Joy2, IK_Joy3, IK_Joy4, IK_Joy5, IK_Joy6, IK_Joy7, IK_Joy8 };
	static const TCHAR* Bindings[8] = { TEXT("Fire"), TEXT("AltFire"), TEXT("Jump"), TEXT("Duck"), TEXT("NextWeapon"), TEXT("PrevWeapon"), TEXT("ShowScores"), TEXT("Talk") };
	for( INT i=0; i<8; ++i )
		WiiInputTestCheck( "User.ini Joy1..Joy8 binding", Input && Input->Bindings[Keys[i]].Len() && appStricmp(*Input->Bindings[Keys[i]],Bindings[i])==0, "configured Joy1..Joy8 binding is missing" );
	printf( "UTW_INPUT start DM-Deck16][\n" );
	unguard;
}

UBOOL WiiInputTestTick( UEngine* Engine, INT TickCount )
{
	guard(WiiInputTestTick);
	APlayerPawn* Actor = WiiInputTestActor( Engine );
	UViewport* Viewport = WiiInputTestViewport( Engine );
	if( GInputTestStage==INPUT_WAITING )
	{
		if( WiiInputTestReady(Actor) )
		{
			WiiInputTestCheck( "PlayerWalking on ground", 1, "player did not reach PlayerWalking" );
			GInputTestStage = INPUT_WPAD_FIRE0;
			WiiInputTestConfigureStage( Engine, GInputTestStage );
		}
		else if( TickCount>1800 )
		{
			WiiInputTestCheck( "PlayerWalking on ground", 0, "player did not reach PlayerWalking before timeout" );
			GInputTestStage = INPUT_FINISHED;
			WiiInputSetTestOverride( NULL );
			printf( "UTW_INPUT FAIL\n" );
			return 1;
		}
		return 0;
	}

	if( GInputTestStage==INPUT_FINISHED )
	{
		return 1;
	}

	// Released frames between the button stages; the B press leaves the typing line.
	if( GInputTestGap )
	{
		appMemzero( &GInputTestRaw, sizeof(GInputTestRaw) );
		if( GInputTestGap==4 && WiiInputTestIsState(Viewport->Console,TEXT("Typing")) )
			WiiInputTestSetPad( 0, PAD_BUTTON_B );
		if( --GInputTestGap==0 )
		{
			UBOOL Clear = !WiiInputTestIsState(Viewport->Console,TEXT("Typing")) && !Actor->bFire && !Actor->bAltFire && !Actor->bDuck;
			for( INT Key=IK_Joy1; Key<=IK_Joy14; ++Key )
				Clear = Clear && !Viewport->Input->KeyDown(Key);
			if( !Clear )
				WiiInputTestCheck( "release between stages", 0, "a key or the typing line stayed active" );
			WiiInputTestConfigureStage( Engine, GInputTestStage );
		}
		return 0;
	}

	++GInputTestAge;
	GInputTestPeakSpeed = Max( GInputTestPeakSpeed, Actor->Velocity.Size2D() );
	if( GInputTestAge<WiiInputTestFrames(GInputTestStage) )
	{
		return 0;
	}

	if( GInputTestStage==INPUT_SET_DEADZONE )
		Engine->Exec( TEXT("set WiiDrv.WiiInput IRDeadZone 80"), *GLog );
	WiiInputTestCheckStage( Engine, GInputTestStage );

	GInputTestStage = (EWiiInputTestStage)(GInputTestStage+1);
	if( GInputTestStage==INPUT_FINISHED )
	{
		WiiInputSetTestOverride( NULL );
		if( GInputTestFailures )
			printf( "UTW_INPUT FAIL\n" );
		else
			printf( "UTW_INPUT PASS\n" );
		return 1;
	}
	if( GInputTestStage<=INPUT_NUNCHUK_HALF || GInputTestStage==INPUT_CLASSIC_RIGHT_HALF )
		GInputTestGap = GInputTestStage>=INPUT_NUNCHUK_HALF ? 30 : 6;
	else
		WiiInputTestConfigureStage( Engine, GInputTestStage );
	return 0;
	unguard;
}
