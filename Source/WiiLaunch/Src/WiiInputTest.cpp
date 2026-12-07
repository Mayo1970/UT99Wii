#include "Core.h"
#include "Engine.h"
#include "UnCon.h"
#include "WiiDrv.h"
#include "WiiInput.h"
#include "WiiUSBInput.h"
#include "WiiVideo.h"

#include <wiiuse/wpad.h>
#include <ogc/pad.h>
#include <gctypes.h>
#include <wiikeyboard/keyboard.h>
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
	INPUT_USB_W_PRESS,
	INPUT_USB_W_RELEASE,
	INPUT_USB_SPACE_PRESS,
	INPUT_USB_SPACE_RELEASE,
	INPUT_USB_DIGIT,
	INPUT_USB_SHIFT_BOTH,
	INPUT_USB_SHIFT_ONE_RELEASE,
	INPUT_USB_SHIFT_LAST_RELEASE,
	INPUT_USB_TALK,
	INPUT_USB_CHAT,
	INPUT_USB_BACKSPACE,
	INPUT_USB_REPEAT,
	INPUT_USB_ESCAPE,
	INPUT_USB_UWINDOW_OPEN,
	INPUT_USB_UWINDOW_MOUSE,
	INPUT_USB_UWINDOW_TEXT,
	INPUT_USB_UWINDOW_ENTER,
	INPUT_USB_UWINDOW_CLOSE,
	INPUT_USB_TYPING_OPEN,
	INPUT_USB_TYPING_MOUSE,
	INPUT_USB_TYPING_CLOSE,
	INPUT_USB_V_PRESS,
	INPUT_USB_V_MODE,
	INPUT_USB_V_RELEASE,
	INPUT_USB_MOUSE_GAME,
	INPUT_USB_MOUSE_FIRE,
	INPUT_USB_MOUSE_RELEASE,
	INPUT_USB_MOUSE_CLICK,
	INPUT_USB_MOUSE_WHEEL,
	INPUT_USB_KEYBOARD_HELD,
	INPUT_USB_KEYBOARD_GONE,
	INPUT_USB_SHARED_ESCAPE,
	INPUT_USB_SHARED_ESCAPE_RELEASE,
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
static FLOAT GInputTestMenuMouseY = 0.f;
static UBOOL GInputTestInvertBefore = 0;
static INT GInputTestUSBRepeatLength = 0;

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

static FLOAT WiiInputTestGUIScale( UConsole* Console )
{
	if( !Console )
		return 1.f;
	for( TFieldIterator<UObjectProperty> It(Console->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),TEXT("Root"))==0 )
		{
			UObject* Root = *(UObject**)((BYTE*)Console+It->Offset);
			if( !Root )
				return 1.f;
			for( TFieldIterator<UFloatProperty> F(Root->GetClass()); F; ++F )
				if( appStricmp(F->GetName(),TEXT("GUIScale"))==0 )
					return *(FLOAT*)((BYTE*)Root+F->Offset);
			return 1.f;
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

static INT WiiInputTestStringLength( UObject* Object, const TCHAR* Name )
{
	if( !Object )
		return -1;
	for( TFieldIterator<UStrProperty> It(Object->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
			return (*(FString*)((BYTE*)Object+It->Offset)).Len();
	return -1;
}

static UBOOL WiiInputTestStringStartsWith( UObject* Object, const TCHAR* Name, const TCHAR* Prefix )
{
	if( !Object )
		return 0;
	for( TFieldIterator<UStrProperty> It(Object->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
		{
			return appStrnicmp( **(FString*)((BYTE*)Object+It->Offset), Prefix, appStrlen(Prefix) )==0;
		}
	return 0;
}

static UBOOL WiiInputTestStringEquals( UObject* Object, const TCHAR* Name, const TCHAR* Expected )
{
	if( !Object )
		return 0;
	for( TFieldIterator<UStrProperty> It(Object->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
		{
			FString Value = *(FString*)((BYTE*)Object+It->Offset);
			return appStricmp( *Value, Expected )==0;
		}
	return 0;
}

static UObject* WiiInputTestObjectProperty( UObject* Object, const TCHAR* Name )
{
	if( !Object )
		return NULL;
	for( TFieldIterator<UObjectProperty> It(Object->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
			return *(UObject**)((BYTE*)Object+It->Offset);
	return NULL;
}

static UBOOL WiiInputTestConsoleEditValueEquals( const TCHAR* Expected )
{
	for( FObjectIterator It; It; ++It )
	{
		UObject* Object = *It;
		if( appStricmp(Object->GetClass()->GetName(),TEXT("UWindowConsoleClientWindow"))!=0 )
			continue;
		UObject* EditControl = WiiInputTestObjectProperty( Object, TEXT("EditControl") );
		UObject* EditBox = WiiInputTestObjectProperty( EditControl, TEXT("EditBox") );
		if( WiiInputTestStringEquals(EditBox,TEXT("Value"),Expected) )
			return 1;
	}
	return 0;
}

static UBOOL WiiInputTestConsoleBool( UConsole* Console, const TCHAR* Name )
{
	if( !Console )
		return 0;
	for( TFieldIterator<UBoolProperty> It(Console->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
			return (*(BITFIELD*)((BYTE*)Console+It->Offset)&It->BitMask)!=0;
	return 0;
}

static FLOAT WiiInputTestClassFloat( const TCHAR* ClassName, const TCHAR* PropertyName )
{
	UClass* Class = UObject::StaticLoadClass( UObject::StaticClass(), NULL, ClassName, NULL, LOAD_NoWarn, NULL );
	UObject* Defaults = Class ? Class->GetDefaultObject() : NULL;
	if( !Defaults )
		return 0.f;
	for( TFieldIterator<UFloatProperty> It(Defaults->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),PropertyName)==0 )
			return *(FLOAT*)((BYTE*)Defaults+It->Offset);
	return 0.f;
}

static void WiiInputTestPushUSB( BYTE Type, BYTE KeyCode, _WORD Symbol, _WORD Modifiers, BYTE Buttons, INT DX, INT DY, INT DZ )
{
	FWiiUSBEvent Event;
	Event.Type = Type;
	Event.KeyCode = KeyCode;
	Event.Symbol = Symbol;
	Event.Modifiers = Modifiers;
	Event.Buttons = Buttons;
	Event.DX = DX;
	Event.DY = DY;
	Event.DZ = DZ;
	WiiUSBInputTestPush( Event );
}

static void WiiInputTestPushUSBKey( UBOOL Press, BYTE KeyCode, _WORD Symbol, _WORD Modifiers )
{
	WiiInputTestPushUSB( Press ? KEY_PRESS : KEY_RELEASE, KeyCode, Press ? Symbol : 0, Modifiers, 0, 0, 0, 0 );
}

static BYTE WiiInputTestUSBKeyCode( TCHAR Character )
{
	if( Character>='a' && Character<='z' )
		return 4 + (Character-'a');
	if( Character>='A' && Character<='Z' )
		return 4 + (Character-'A');
	if( Character>='1' && Character<='9' )
		return 30 + (Character-'1');
	if( Character=='0' )
		return 39;
	switch( Character )
	{
		case ' ': return 44;
		case '-': return 45;
		case '=': return 46;
		case '[': return 47;
		case ']': return 48;
		case '\\': return 49;
		case ';': return 51;
		case '\'': return 52;
		case '`': return 53;
		case ',': return 54;
		case '.': return 55;
		case '/': return 56;
	}
	return 0;
}

static void WiiInputTestPushUSBText( const TCHAR* Text )
{
	for( INT Index=0; Text[Index]; ++Index )
	{
		TCHAR Character = Text[Index];
		BYTE KeyCode = WiiInputTestUSBKeyCode( Character );
		if( !KeyCode )
			continue;
		_WORD Modifiers = Character>='A' && Character<='Z' ? MOD_SHIFT_L : 0;
		WiiInputTestPushUSBKey( 1, KeyCode, (_WORD)Character, Modifiers );
		WiiInputTestPushUSBKey( 0, KeyCode, 0, Modifiers );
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

	UBOOL Letters = 1;
	for( BYTE KeyCode=4; KeyCode<=29; ++KeyCode )
		Letters &= WiiUSBKeyToInput(KeyCode,0)==IK_A+(KeyCode-4);
	WiiInputTestCheck( "USB HID A-Z mapping", Letters, "a letter HID usage mapped to the wrong EInputKey" );
	UBOOL Digits = 1;
	for( BYTE KeyCode=30; KeyCode<=38; ++KeyCode )
		Digits &= WiiUSBKeyToInput(KeyCode,0)==IK_1+(KeyCode-30);
	Digits &= WiiUSBKeyToInput(39,0)==IK_0;
	WiiInputTestCheck( "USB HID 1-0 mapping", Digits, "a digit HID usage mapped to the wrong EInputKey" );
	UBOOL KeypadNumeric = 1;
	for( BYTE KeyCode=89; KeyCode<=97; ++KeyCode )
		KeypadNumeric &= WiiUSBKeyToInput(KeyCode,MOD_NUMLOCK)==IK_NumPad1+(KeyCode-89);
	KeypadNumeric &= WiiUSBKeyToInput(98,MOD_NUMLOCK)==IK_NumPad0;
	KeypadNumeric &= WiiUSBKeyToInput(99,MOD_NUMLOCK)==IK_NumPadPeriod;
	WiiInputTestCheck( "USB keypad with NumLock", KeypadNumeric, "NumLock did not select keypad digits" );
	UBOOL KeypadNavigation = WiiUSBKeyToInput(89,0)==IK_End && WiiUSBKeyToInput(90,0)==IK_Down
		&& WiiUSBKeyToInput(91,0)==IK_PageDown && WiiUSBKeyToInput(92,0)==IK_Left && WiiUSBKeyToInput(93,0)==0
		&& WiiUSBKeyToInput(94,0)==IK_Right && WiiUSBKeyToInput(95,0)==IK_Home && WiiUSBKeyToInput(96,0)==IK_Up
		&& WiiUSBKeyToInput(97,0)==IK_PageUp && WiiUSBKeyToInput(98,0)==IK_Insert && WiiUSBKeyToInput(99,0)==IK_Delete
		&& WiiUSBKeyToInput(89,MOD_NUMLOCK|MOD_SHIFT_L)==IK_End;
	WiiInputTestCheck( "USB keypad navigation", KeypadNavigation, "NumLock off or shifted keypad did not act as navigation" );
	WiiInputTestCheck( "USB control character suppression", WiiUSBKeyToChar('x',MOD_ANYCONTROL)==0 && WiiUSBKeyToChar('x',MOD_ANYMETA)==0, "Ctrl or Meta did not suppress text" );
	WiiInputTestCheck( "USB AltGr printable character", WiiUSBKeyToChar(0xe9,MOD_ANYCONTROL|MOD_MODESHIFT)==0xe9, "AltGr did not preserve the translated character" );
	WiiInputTestCheck( "USB keypad text symbols", WiiUSBKeyToChar(0xf231,0)=='1' && WiiUSBKeyToChar(0xf22a,0)=='*'
		&& WiiUSBKeyToChar(0xf23d,0)=='=' && WiiUSBKeyToChar(0xf220,0)==' ', "keypad keysym was not converted to ASCII" );
	WiiInputTestCheck( "USB unknown key mapping", WiiUSBKeyToInput(250,0)==0 && WiiUSBKeyToChar(0xf500,0)==0, "unknown key or void keysym was not ignored" );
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
		{
			GInputTestMenuMouseX = WiiInputTestConsoleFloat(WiiInputTestViewport(Engine)->Console,TEXT("MouseX"));
			GInputTestMenuMouseY = WiiInputTestConsoleFloat(WiiInputTestViewport(Engine)->Console,TEXT("MouseY"));
		}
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
			GInputTestRaw.PAD[0].SubStickY = -64;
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
		case INPUT_USB_W_PRESS: WiiInputTestPushUSBKey(1,26,'w',0); break;
		case INPUT_USB_W_RELEASE: WiiInputTestPushUSBKey(0,26,0,0); break;
		case INPUT_USB_SPACE_PRESS: WiiInputTestPushUSBKey(1,44,' ',0); break;
		case INPUT_USB_SPACE_RELEASE: WiiInputTestPushUSBKey(0,44,0,0); break;
		case INPUT_USB_DIGIT: WiiInputTestPushUSBKey(1,30,'1',0); WiiInputTestPushUSBKey(0,30,0,0); break;
		case INPUT_USB_SHIFT_BOTH: WiiInputTestPushUSBKey(1,225,0,0); WiiInputTestPushUSBKey(1,229,0,0); break;
		case INPUT_USB_SHIFT_ONE_RELEASE: WiiInputTestPushUSBKey(0,225,0,0); break;
		case INPUT_USB_SHIFT_LAST_RELEASE: WiiInputTestPushUSBKey(0,229,0,0); break;
		case INPUT_USB_TALK: WiiInputTestPushUSBKey(1,23,'t',0); WiiInputTestPushUSBKey(0,23,0,0); break;
		case INPUT_USB_CHAT:
			WiiInputTestPushUSBKey(1,11,'h',0); WiiInputTestPushUSBKey(0,11,0,0);
			WiiInputTestPushUSBKey(1,12,'i',0); WiiInputTestPushUSBKey(0,12,0,0);
			break;
		case INPUT_USB_BACKSPACE: WiiInputTestPushUSBKey(1,42,0,0); WiiInputTestPushUSBKey(0,42,0,0); break;
		case INPUT_USB_REPEAT: WiiInputTestPushUSBKey(1,4,'a',0); break;
		case INPUT_USB_ESCAPE: WiiInputTestPushUSBKey(0,4,0,0); WiiInputTestPushUSBKey(1,41,0,0); WiiInputTestPushUSBKey(0,41,0,0); break;
		case INPUT_USB_UWINDOW_OPEN: WiiInputTestPushUSBKey(1,53,'`',0); WiiInputTestPushUSBKey(0,53,0,0); break;
		case INPUT_USB_UWINDOW_MOUSE:
			GInputTestMenuMouseX = WiiInputTestConsoleFloat(WiiInputTestViewport(Engine)->Console,TEXT("MouseX"));
			WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 20, 0, 0 );
			break;
		case INPUT_USB_UWINDOW_TEXT: WiiInputTestPushUSBText( TEXT("set wiidrv.wiiinput irdeadzone 55") ); break;
		case INPUT_USB_UWINDOW_ENTER: WiiInputTestPushUSBKey(1,40,0,0); WiiInputTestPushUSBKey(0,40,0,0); break;
		case INPUT_USB_UWINDOW_CLOSE: WiiInputTestPushUSBKey(1,53,'`',0); WiiInputTestPushUSBKey(0,53,0,0); break;
		case INPUT_USB_TYPING_OPEN: WiiInputTestPushUSBKey(1,23,'t',0); WiiInputTestPushUSBKey(0,23,0,0); break;
		case INPUT_USB_TYPING_MOUSE: WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 50, 0, 0 ); break;
		case INPUT_USB_TYPING_CLOSE: WiiInputTestPushUSBKey(1,41,0,0); WiiInputTestPushUSBKey(0,41,0,0); break;
		case INPUT_USB_V_PRESS:
			WiiInputTestPushUSBKey(1,25,'v',0);
			break;
		case INPUT_USB_V_RELEASE:
			WiiInputTestPushUSBKey(0,25,0,0);
			break;
		case INPUT_USB_MOUSE_GAME: WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 100, -100, 0 ); break;
		case INPUT_USB_MOUSE_FIRE: WiiInputTestPushUSB( MOUSE, 0, 0, 0, 1, 0, 0, 0 ); break;
		case INPUT_USB_MOUSE_RELEASE: WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 0, 0, 0 ); break;
		case INPUT_USB_MOUSE_CLICK:
			WiiInputTestPushUSB( MOUSE, 0, 0, 0, 1, 0, 0, 0 );
			WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 0, 0, 0 );
			break;
		case INPUT_USB_MOUSE_WHEEL:
			WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 0, 0, 1 );
			WiiInputTestPushUSB( MOUSE, 0, 0, 0, 0, 0, 0, -1 );
			break;
		case INPUT_USB_KEYBOARD_HELD: WiiInputTestPushUSBKey(1,26,'w',0); break;
		case INPUT_USB_KEYBOARD_GONE: WiiInputTestPushUSB(KEYBOARD_GONE,0,0,0,0,0,0,0); break;
		case INPUT_USB_SHARED_ESCAPE:
			WiiInputTestSetPad( 0, PAD_BUTTON_START );
			WiiInputTestPushUSBKey(1,41,0,0);
			break;
		case INPUT_USB_SHARED_ESCAPE_RELEASE: WiiInputTestPushUSBKey(0,41,0,0); break;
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
	if( Stage==INPUT_USB_W_PRESS ) return 30;
	if( Stage==INPUT_USB_REPEAT ) return 72;
	if( Stage==INPUT_USB_V_MODE ) return 30;
	// The speech window slides out before the menu state ends.
	if( Stage==INPUT_USB_V_RELEASE ) return 90;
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
				FLOAT Scale = WiiInputTestGUIScale(Console);
				INT SafeX, SafeY, SafeWidth, SafeHeight;
				WiiVideoGetSafeAreaRect(&SafeX,&SafeY,&SafeWidth,&SafeHeight);
				FLOAT PointX = Viewport ? ((420.f/640.f)*(FLOAT)WiiVideoGetEfbWidth()-SafeX)*(FLOAT)Viewport->SizeX/(FLOAT)SafeWidth : 0.f;
				FLOAT PointY = Viewport ? ((240.f/480.f)*(FLOAT)WiiVideoGetEfbHeight()-SafeY)*(FLOAT)Viewport->SizeY/(FLOAT)SafeHeight : 0.f;
				Passed = Viewport && Console && WiiInputTestWasSent(IK_MouseX,IST_Axis)
					&& fabsf(WiiInputTestConsoleFloat(Console,TEXT("MouseX"))*Scale-PointX)<1.0f
					&& fabsf(WiiInputTestConsoleFloat(Console,TEXT("MouseY"))*Scale-PointY)<1.0f;
			}
			Detail = "IR cursor did not move to the pointed position";
			break;
		case INPUT_MENU_GC_STICK:
			Name = "GameCube stick moves menu cursor";
			Passed = Viewport && Viewport->Console && WiiInputTestWasSent(IK_MouseX,IST_Axis) && WiiInputTestLastDelta(IK_MouseX,IST_Axis)>0.f
				&& WiiInputTestConsoleFloat(Viewport->Console,TEXT("MouseX"))>GInputTestMenuMouseX
				&& WiiInputTestLastDelta(IK_MouseY,IST_Axis)<0.f && WiiInputTestConsoleFloat(Viewport->Console,TEXT("MouseY"))>GInputTestMenuMouseY;
			Detail = "GameCube stick down-right did not move the cursor down and right";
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
		case INPUT_USB_W_PRESS:
			Name = "USB W moves forward";
			Passed = Actor && Input && Input->KeyDown(IK_W) && GInputTestPeakSpeed>0.f;
			Detail = "USB W did not hold MoveForward or move the player";
			break;
		case INPUT_USB_W_RELEASE:
			Name = "USB W release stops forward input";
			Passed = Input && !Input->KeyDown(IK_W) && WiiInputTestWasSent(IK_W,IST_Release);
			Detail = "USB W remained held after release";
			break;
		case INPUT_USB_SPACE_PRESS:
			Name = "USB Space jumps";
			Passed = Actor && Input && Input->KeyDown(IK_Space) && Actor->Velocity.Z>0.f;
			Detail = "USB Space did not hold Jump or lift the player";
			break;
		case INPUT_USB_SPACE_RELEASE:
			Name = "USB Space release";
			Passed = Input && !Input->KeyDown(IK_Space) && WiiInputTestWasSent(IK_Space,IST_Release);
			Detail = "USB Space remained held after release";
			break;
		case INPUT_USB_DIGIT:
			Name = "USB digit reaches the standard key binding";
			Passed = WiiInputTestWasSent(IK_1,IST_Press) && WiiInputTestWasSent(IK_1,IST_Release);
			Detail = "USB digit 1 did not send its press and release";
			break;
		case INPUT_USB_SHIFT_BOTH:
			Name = "USB left and right Shift share one press";
			Passed = Input && Input->KeyDown(IK_Shift) && WiiInputTestEventCount(IK_Shift,IST_Press)==1 && !WiiInputTestWasSent(IK_Shift,IST_Release);
			Detail = "both USB Shift keys did not produce one held Shift";
			break;
		case INPUT_USB_SHIFT_ONE_RELEASE:
			Name = "USB Shift stays held until both are released";
			Passed = Input && Input->KeyDown(IK_Shift) && !WiiInputTestWasSent(IK_Shift,IST_Release);
			Detail = "releasing one physical Shift released the shared key";
			break;
		case INPUT_USB_SHIFT_LAST_RELEASE:
			Name = "last USB Shift release clears Shift";
			Passed = Input && !Input->KeyDown(IK_Shift) && WiiInputTestEventCount(IK_Shift,IST_Release)==1;
			Detail = "the final physical Shift release was not sent once";
			break;
		case INPUT_USB_TALK:
			Name = "USB T opens Talk without typing t";
			Passed = WiiInputTestIsState(Viewport ? Viewport->Console : NULL,TEXT("Typing"))
				&& WiiInputTestStringEquals(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"),TEXT("Say "));
			Detail = "Talk did not open with only the Say prompt";
			break;
		case INPUT_USB_CHAT:
			Name = "USB chat text reaches TypedStr";
			Passed = WiiInputTestStringEquals(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"),TEXT("Say hi"));
			Detail = "USB h and i did not append to the Talk line";
			break;
		case INPUT_USB_BACKSPACE:
			Name = "USB Backspace edits the typing line";
			Passed = WiiInputTestStringEquals(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"),TEXT("Say h"));
			Detail = "USB Backspace did not remove the last typed character";
			break;
		case INPUT_USB_REPEAT:
			Name = "USB key repeats in Typing";
			GInputTestUSBRepeatLength = WiiInputTestStringLength(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"));
			Passed = WiiInputTestStringStartsWith(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"),TEXT("Say ha")) && GInputTestUSBRepeatLength>=8;
			Detail = "held USB a did not repeat several characters in Typing";
			break;
		case INPUT_USB_ESCAPE:
			Name = "USB Escape leaves Typing";
			Passed = !WiiInputTestIsState(Viewport ? Viewport->Console : NULL,TEXT("Typing"))
				&& WiiInputTestStringEquals(Viewport ? Viewport->Console : NULL,TEXT("TypedStr"),TEXT(""));
			Detail = "USB Escape did not clear and leave the typing line";
			break;
		case INPUT_USB_UWINDOW_OPEN:
			Name = "USB Tilde opens UWindow console";
			Passed = WiiInputTestIsMenu(Viewport ? Viewport->Console : NULL) && WiiInputTestConsoleBool(Viewport ? Viewport->Console : NULL,TEXT("bShowConsole"));
			Detail = "USB Tilde did not open the UWindow console";
			break;
		case INPUT_USB_UWINDOW_MOUSE:
			Name = "USB mouse moves the UWindow cursor";
			{
				UConsole* Console = Viewport ? Viewport->Console : NULL;
				FLOAT Scale = WiiInputTestMouseScale(Console);
				Passed = Console && WiiInputTestWasSent(IK_MouseX,IST_Axis)
					&& fabsf(WiiInputTestLastDelta(IK_MouseX,IST_Axis)-20.f)<0.1f
					&& fabsf((WiiInputTestConsoleFloat(Console,TEXT("MouseX"))-GInputTestMenuMouseX)-20.f*Scale)<0.1f;
			}
			Detail = "USB dx did not move MouseX by dx times MouseScale";
			break;
		case INPUT_USB_UWINDOW_TEXT:
			Name = "USB text reaches UWindow edit box";
			Passed = WiiInputTestConsoleEditValueEquals(TEXT("set wiidrv.wiiinput irdeadzone 55"));
			Detail = "typed command did not reach UWindowConsoleClientWindow.EditControl.EditBox.Value";
			break;
		case INPUT_USB_UWINDOW_ENTER:
			Name = "USB Enter executes UWindow command";
			Passed = WiiInputTestClassFloat(TEXT("WiiDrv.WiiInput"),TEXT("IRDeadZone"))==55.f;
			Detail = "Enter did not execute the command from the UWindow edit box";
			break;
		case INPUT_USB_UWINDOW_CLOSE:
			Name = "USB Tilde closes UWindow console";
			Passed = !WiiInputTestConsoleBool(Viewport ? Viewport->Console : NULL,TEXT("bShowConsole"));
			Detail = "USB Tilde left the UWindow console visible";
			break;
		case INPUT_USB_TYPING_OPEN:
			Name = "USB Talk typing mode opens";
			Passed = WiiInputTestIsState(Viewport ? Viewport->Console : NULL,TEXT("Typing"));
			Detail = "USB T did not enter Typing";
			break;
		case INPUT_USB_TYPING_MOUSE:
			Name = "USB mouse motion is dropped while Typing";
			Passed = !WiiInputTestWasSent(IK_MouseX,IST_Axis) && !WiiInputTestWasSent(IK_MouseY,IST_Axis);
			Detail = "USB motion reached the viewport while Typing";
			break;
		case INPUT_USB_TYPING_CLOSE:
			Name = "USB Escape closes Typing";
			Passed = !WiiInputTestIsState(Viewport ? Viewport->Console : NULL,TEXT("Typing"));
			Detail = "USB Escape left Typing active";
			break;
		case INPUT_USB_V_PRESS:
			Name = "USB V opens the speech window";
			Passed = WiiInputTestIsMenu(Viewport ? Viewport->Console : NULL) && WiiInputTestConsoleBool(Viewport ? Viewport->Console : NULL,TEXT("bShowSpeech"));
			Detail = "USB V did not reach its speech binding";
			break;
		case INPUT_USB_V_MODE:
			Name = "mode change does not synthesize USB V release";
			Passed = WiiInputTestEventCount(IK_V,IST_Release)==0 && WiiInputTestConsoleBool(Viewport ? Viewport->Console : NULL,TEXT("bShowSpeech"));
			Detail = "mode change released USB V before the physical key-up";
			break;
		case INPUT_USB_V_RELEASE:
			Name = "USB V releases on physical key-up";
			Passed = WiiInputTestEventCount(IK_V,IST_Release)==1 && !WiiInputTestConsoleBool(Viewport ? Viewport->Console : NULL,TEXT("bShowSpeech"))
				&& !WiiInputTestIsMenu(Viewport ? Viewport->Console : NULL);
			Detail = "physical USB V release was not sent exactly once";
			break;
		case INPUT_USB_MOUSE_GAME:
			Name = "USB mouse aims in game";
			Passed = Actor && WiiInputTestWasSent(IK_MouseX,IST_Axis) && WiiInputTestWasSent(IK_MouseY,IST_Axis)
				&& WiiInputTestLastDelta(IK_MouseX,IST_Axis)==100.f && WiiInputTestLastDelta(IK_MouseY,IST_Axis)==100.f
				&& WiiInputTestRotDelta(GInputTestStageStartYaw,Actor->ViewRotation.Yaw)>0
				&& WiiInputTestRotDelta(GInputTestStageStartPitch,Actor->ViewRotation.Pitch)>0;
			Detail = "USB dx/dy did not turn right and look up";
			break;
		case INPUT_USB_MOUSE_FIRE:
			Name = "USB left mouse holds Fire";
			Passed = Actor && Input && Actor->bFire && Input->KeyDown(IK_LeftMouse);
			Detail = "USB left button did not hold Fire";
			break;
		case INPUT_USB_MOUSE_RELEASE:
			Name = "USB left mouse release clears Fire";
			Passed = Actor && Input && !Actor->bFire && !Input->KeyDown(IK_LeftMouse);
			Detail = "USB left button stayed held after release";
			break;
		case INPUT_USB_MOUSE_CLICK:
			Name = "USB mouse press and release in one frame";
			Passed = WiiInputTestEventCount(IK_LeftMouse,IST_Press)==1 && WiiInputTestEventCount(IK_LeftMouse,IST_Release)==1;
			Detail = "same-frame USB click lost one of its transitions";
			break;
		case INPUT_USB_MOUSE_WHEEL:
			Name = "USB mouse wheel sends both steps";
			Passed = WiiInputTestEventCount(IK_MouseW,IST_Axis)==2
				&& WiiInputTestEventCount(IK_MouseWheelUp,IST_Press)==1 && WiiInputTestEventCount(IK_MouseWheelUp,IST_Release)==1
				&& WiiInputTestEventCount(IK_MouseWheelDown,IST_Press)==1 && WiiInputTestEventCount(IK_MouseWheelDown,IST_Release)==1;
			Detail = "USB wheel axis or up/down click events were missing";
			break;
		case INPUT_USB_KEYBOARD_HELD:
			Name = "USB W held before keyboard disconnect";
			Passed = Input && Input->KeyDown(IK_W);
			Detail = "USB W was not held before disconnect";
			break;
		case INPUT_USB_KEYBOARD_GONE:
			Name = "keyboard disconnect releases USB W";
			Passed = Input && !Input->KeyDown(IK_W) && WiiInputTestWasSent(IK_W,IST_Release);
			Detail = "keyboard disconnect left W held";
			break;
		case INPUT_USB_SHARED_ESCAPE:
			Name = "pad START and USB Escape send one press";
			Passed = WiiInputTestEventCount(IK_Escape,IST_Press)==1 && !WiiInputTestWasSent(IK_Escape,IST_Release);
			Detail = "shared pad and USB Escape ownership duplicated the press or released early";
			break;
		case INPUT_USB_SHARED_ESCAPE_RELEASE:
			Name = "shared Escape sends one release after both owners lift";
			Passed = WiiInputTestEventCount(IK_Escape,IST_Release)==1;
			Detail = "shared pad and USB Escape ownership did not release once";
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
	WiiUSBInputTestSetOverride( 1 );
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
			WiiUSBInputTestSetOverride( 0 );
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
		WiiUSBInputTestSetOverride( 0 );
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
