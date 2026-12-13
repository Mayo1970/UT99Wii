#include "WiiDrv.h"
#include "WiiInput.h"
#include "WiiUSBInput.h"
#include "UnCon.h"
#include "WiiVideo.h"
#ifdef PLATFORM_WII
#include "FMallocWii.h"
#endif

#include <ogc/pad.h>
#include <wiiuse/wpad.h>
#include <wiidrc/wiidrc.h>
#include <math.h>
#include <limits.h>
#include <string.h>

IMPLEMENT_CLASS(UWiiInput);

void UWiiInput::StaticConstructor()
{
	guard(UWiiInput::StaticConstructor);
	new(GetClass(),TEXT("IRDeadZone"),RF_Public)UFloatProperty(CPP_PROPERTY(IRDeadZone),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("IRSensitivity"),RF_Public)UFloatProperty(CPP_PROPERTY(IRSensitivity),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("IRMaxDelta"),RF_Public)UFloatProperty(CPP_PROPERTY(IRMaxDelta),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("IRYawRange"),RF_Public)UFloatProperty(CPP_PROPERTY(IRYawRange),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("IRPitchRange"),RF_Public)UFloatProperty(CPP_PROPERTY(IRPitchRange),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("ScaleXYZ"),RF_Public)UFloatProperty(CPP_PROPERTY(ScaleXYZ),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("ScaleRUV"),RF_Public)UFloatProperty(CPP_PROPERTY(ScaleRUV),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("MenuStickSpeed"),RF_Public)UFloatProperty(CPP_PROPERTY(MenuStickSpeed),TEXT("WiiInput"),CPF_Config);
	new(GetClass(),TEXT("MenuCursorScale"),RF_Public)UFloatProperty(CPP_PROPERTY(MenuCursorScale),TEXT("WiiInput"),CPF_Config);
	IRDeadZone = 40.f;
	IRSensitivity = 0.15f;
	IRMaxDelta = 25.f;
	IRYawRange = 50.f;
	IRPitchRange = 30.f;
	ScaleXYZ = 1000.f;
	ScaleRUV = 2000.f;
	MenuStickSpeed = 765.f;
	MenuCursorScale = 1.5f;
	unguard;
}

#if defined(UT99WII_INPUT_TEST) || defined(UT99WII_NET_TEST)
static FWiiRawPads* GTestRawPads = NULL;
static BYTE GTestEvents[IK_MAX][IST_MAX];
static BYTE GTestEventCounts[IK_MAX][IST_MAX];
static FLOAT GTestDeltas[IK_MAX][IST_MAX];

void WiiInputSetTestOverride( FWiiRawPads* Raw )
{
	guard(WiiInputSetTestOverride);
	GTestRawPads = Raw;
	unguard;
}

void WiiInputTestClearEvents()
{
	appMemzero( GTestEvents, sizeof(GTestEvents) );
	appMemzero( GTestEventCounts, sizeof(GTestEventCounts) );
	appMemzero( GTestDeltas, sizeof(GTestDeltas) );
}

UBOOL WiiInputTestWasSent( INT Key, EInputAction Action )
{
	return Key>0 && Key<IK_MAX && Action>=IST_None && Action<IST_MAX && GTestEvents[Key][Action];
}

FLOAT WiiInputTestLastDelta( INT Key, EInputAction Action )
{
	return Key>0 && Key<IK_MAX && Action>=IST_None && Action<IST_MAX ? GTestDeltas[Key][Action] : 0.f;
}

INT WiiInputTestEventCount( INT Key, EInputAction Action )
{
	return Key>0 && Key<IK_MAX && Action>=IST_None && Action<IST_MAX ? GTestEventCounts[Key][Action] : 0;
}
#endif

static FLOAT WiiClamp( FLOAT Value, FLOAT MinValue, FLOAT MaxValue )
{
	return Value < MinValue ? MinValue : Value > MaxValue ? MaxValue : Value;
}

static FLOAT WiiNonnegative( FLOAT Value )
{
	return Value>=0.f && Value==Value && Value<1000000.f ? Value : 0.f;
}

static void WiiPolarStick( FLOAT Mag, FLOAT Ang, FLOAT& X, FLOAT& Y, FLOAT& Length )
{
	X = Y = Length = 0.f;
	if( !(Mag>0.15f) || !(Ang==Ang) )
		return;

	FLOAT Scaled = WiiClamp( (Mag-0.15f)/0.85f, 0.f, 1.f );
	FLOAT Radians = Ang * (3.14159265358979323846f/180.f);
	X = sinf(Radians) * Scaled;
	Y = cosf(Radians) * Scaled;
	Length = Scaled;
}

static void WiiRadialStick( INT RawX, INT RawY, FLOAT Range, FLOAT& X, FLOAT& Y, FLOAT& Length )
{
	X = Y = Length = 0.f;
	FLOAT Magnitude = sqrtf((FLOAT)(RawX*RawX + RawY*RawY));
	if( !(Magnitude>20.f) )
		return;

	FLOAT Scaled = WiiClamp( (Magnitude-20.f)/(Range-20.f), 0.f, 1.f );
	X = ((FLOAT)RawX/Magnitude) * Scaled;
	Y = ((FLOAT)RawY/Magnitude) * Scaled;
	Length = Scaled;
}

static void WiiSelectStick( FLOAT X, FLOAT Y, FLOAT Length, FLOAT& BestX, FLOAT& BestY, FLOAT& BestLength )
{
	if( Length > BestLength )
	{
		BestX = X;
		BestY = Y;
		BestLength = Length;
	}
}

static UBOOL GWiimoteReady[4];

void WiiInputReadHardware( FWiiRawPads& Raw )
{
	guard(WiiInputReadHardware);
	appMemzero( &Raw, sizeof(Raw) );
#if defined(UT99WII_INPUT_TEST) || defined(UT99WII_NET_TEST)
	if( GTestRawPads )
	{
		Raw = *GTestRawPads;
		return;
	}
#endif

	for( INT Channel=0; Channel<4; ++Channel )
	{
		u32 Expansion = WPAD_EXP_NONE;
		if( WPAD_Probe(Channel,&Expansion)!=WPAD_ERR_NONE )
		{
			GWiimoteReady[Channel] = 0;
			continue;
		}
		// libogc resets the IR resolution on each connect and ignores both calls before one.
		if( !GWiimoteReady[Channel] )
		{
			GWiimoteReady[Channel] = 1;
			WPAD_SetDataFormat( Channel, WPAD_FMT_BTNS_ACC_IR );
			WPAD_SetVRes( Channel, 640, 480 );
		}

		WPADData* Data = WPAD_Data(Channel);
		if( !Data )
			continue;

		FWiiRawWiimote& Pad = Raw.Wiimote[Channel];
		Pad.Connected = 1;
		Pad.Held = WPAD_ButtonsHeld(Channel);
		Pad.Expansion = (INT)Expansion;
		if( Expansion==WPAD_EXP_NUNCHUK )
		{
			Pad.NunchukMag = Data->exp.nunchuk.js.mag;
			Pad.NunchukAng = Data->exp.nunchuk.js.ang;
		}
		else if( Expansion==WPAD_EXP_CLASSIC )
		{
			Pad.ClassicLeftMag = Data->exp.classic.ljs.mag;
			Pad.ClassicLeftAng = Data->exp.classic.ljs.ang;
			Pad.ClassicRightMag = Data->exp.classic.rjs.mag;
			Pad.ClassicRightAng = Data->exp.classic.rjs.ang;
		}
		Pad.IRValid = Data->ir.valid!=0;
		Pad.IRSmoothValid = Data->ir.smooth_valid!=0;
		Pad.IRX = Data->ir.x;
		Pad.IRY = Data->ir.y;
		Pad.IRSX = Data->ir.sx;
		Pad.IRSY = Data->ir.sy;
		Pad.IRAspect = (INT)Data->ir.aspect;
		Pad.IROffsetX = Data->ir.offset[0];
		Pad.IROffsetY = Data->ir.offset[1];
	}

	DWORD PadMask = WiiDrvGetPadMask();
	for( INT Channel=0; Channel<4; ++Channel )
	{
		if( !(PadMask & (1u<<Channel)) )
			continue;

		FWiiRawPAD& Pad = Raw.PAD[Channel];
		Pad.Connected = 1;
		Pad.Held = PAD_ButtonsHeld(Channel);
		Pad.StickX = PAD_StickX(Channel);
		Pad.StickY = PAD_StickY(Channel);
		Pad.SubStickX = PAD_SubStickX(Channel);
		Pad.SubStickY = PAD_SubStickY(Channel);
		Pad.TriggerL = PAD_TriggerL(Channel);
		Pad.TriggerR = PAD_TriggerR(Channel);
	}

	// WiiDrvPump scans the GamePad once per frame.
	if( WiiDRC_Inited() && WiiDRC_Connected() )
	{
		const WiiDRCData* Data = WiiDRC_Data();
		Raw.DRC.Connected = 1;
		Raw.DRC.Held = Data->button;
		Raw.DRC.StickX = Data->xAxisL;
		Raw.DRC.StickY = Data->yAxisL;
		Raw.DRC.SubStickX = Data->xAxisR;
		Raw.DRC.SubStickY = Data->yAxisR;
	}
	unguard;
}

static void WiiAddWiimoteButtons( DWORD Held, DWORD& Game, DWORD& Menu )
{
	if( Held & WPAD_BUTTON_B ) Game |= WII_GAME_FIRE;
	if( Held & WPAD_BUTTON_A ) Game |= WII_GAME_ALTFIRE;
	if( Held & WPAD_BUTTON_MINUS ) Game |= WII_GAME_SCORES;
	if( Held & WPAD_BUTTON_RIGHT ) Game |= WII_GAME_NEXTWEAPON;
	if( Held & WPAD_BUTTON_LEFT ) Game |= WII_GAME_PREVWEAPON;
	if( Held & WPAD_BUTTON_DOWN ) Game |= WII_GAME_TALK;
	if( Held & WPAD_BUTTON_PLUS ) Game |= WII_GAME_MENU;
	if( Held & WPAD_BUTTON_UP ) Game |= WII_GAME_EXTRA1;
	if( Held & WPAD_BUTTON_1 ) Game |= WII_GAME_EXTRA2;
	if( Held & WPAD_BUTTON_2 ) Game |= WII_GAME_EXTRA3;

	if( Held & WPAD_BUTTON_A ) Menu |= WII_MENU_CLICK;
	if( Held & (WPAD_BUTTON_B|WPAD_BUTTON_PLUS) ) Menu |= WII_MENU_BACK;
	if( Held & WPAD_BUTTON_1 ) Menu |= WII_MENU_ENTER;
	if( Held & WPAD_BUTTON_2 ) Menu |= WII_MENU_RIGHTCLICK;
	if( Held & WPAD_BUTTON_UP ) Menu |= WII_MENU_UP;
	if( Held & WPAD_BUTTON_DOWN ) Menu |= WII_MENU_DOWN;
	if( Held & WPAD_BUTTON_LEFT ) Menu |= WII_MENU_LEFT;
	if( Held & WPAD_BUTTON_RIGHT ) Menu |= WII_MENU_RIGHT;
}

static void WiiAddClassicButtons( DWORD Held, DWORD& Game, DWORD& Menu )
{
	if( Held & WPAD_CLASSIC_BUTTON_ZR ) Game |= WII_GAME_FIRE;
	if( Held & WPAD_CLASSIC_BUTTON_ZL ) Game |= WII_GAME_ALTFIRE;
	if( Held & WPAD_CLASSIC_BUTTON_B ) Game |= WII_GAME_JUMP;
	if( Held & WPAD_CLASSIC_BUTTON_A ) Game |= WII_GAME_CROUCH;
	if( Held & WPAD_CLASSIC_BUTTON_FULL_R ) Game |= WII_GAME_EXTRA6;
	if( Held & WPAD_CLASSIC_BUTTON_FULL_L ) Game |= WII_GAME_EXTRA1;
	if( Held & WPAD_CLASSIC_BUTTON_MINUS ) Game |= WII_GAME_SCORES;
	if( Held & WPAD_CLASSIC_BUTTON_X ) Game |= WII_GAME_NEXTWEAPON;
	if( Held & WPAD_CLASSIC_BUTTON_PLUS ) Game |= WII_GAME_MENU;
	if( Held & WPAD_CLASSIC_BUTTON_Y ) Game |= WII_GAME_PREVWEAPON;
	if( Held & WPAD_CLASSIC_BUTTON_UP ) Game |= WII_GAME_EXTRA2;
	if( Held & WPAD_CLASSIC_BUTTON_DOWN ) Game |= WII_GAME_EXTRA3;
	if( Held & WPAD_CLASSIC_BUTTON_LEFT ) Game |= WII_GAME_EXTRA4;
	if( Held & WPAD_CLASSIC_BUTTON_RIGHT ) Game |= WII_GAME_EXTRA5;

	if( Held & (WPAD_CLASSIC_BUTTON_A|WPAD_CLASSIC_BUTTON_ZR) ) Menu |= WII_MENU_CLICK;
	if( Held & (WPAD_CLASSIC_BUTTON_B|WPAD_CLASSIC_BUTTON_PLUS) ) Menu |= WII_MENU_BACK;
	if( Held & WPAD_CLASSIC_BUTTON_X ) Menu |= WII_MENU_ENTER;
	if( Held & WPAD_CLASSIC_BUTTON_Y ) Menu |= WII_MENU_RIGHTCLICK;
	if( Held & WPAD_CLASSIC_BUTTON_UP ) Menu |= WII_MENU_UP;
	if( Held & WPAD_CLASSIC_BUTTON_DOWN ) Menu |= WII_MENU_DOWN;
	if( Held & WPAD_CLASSIC_BUTTON_LEFT ) Menu |= WII_MENU_LEFT;
	if( Held & WPAD_CLASSIC_BUTTON_RIGHT ) Menu |= WII_MENU_RIGHT;
}

// Same layout as the Classic Controller.
static void WiiAddDRCButtons( _WORD Held, DWORD& Game, DWORD& Menu )
{
	if( Held & WIIDRC_BUTTON_ZR ) Game |= WII_GAME_FIRE;
	if( Held & WIIDRC_BUTTON_ZL ) Game |= WII_GAME_ALTFIRE;
	if( Held & WIIDRC_BUTTON_B ) Game |= WII_GAME_JUMP;
	if( Held & WIIDRC_BUTTON_A ) Game |= WII_GAME_CROUCH;
	if( Held & WIIDRC_BUTTON_R ) Game |= WII_GAME_EXTRA6;
	if( Held & WIIDRC_BUTTON_L ) Game |= WII_GAME_EXTRA1;
	if( Held & WIIDRC_BUTTON_MINUS ) Game |= WII_GAME_SCORES;
	if( Held & WIIDRC_BUTTON_X ) Game |= WII_GAME_NEXTWEAPON;
	if( Held & WIIDRC_BUTTON_PLUS ) Game |= WII_GAME_MENU;
	if( Held & WIIDRC_BUTTON_Y ) Game |= WII_GAME_PREVWEAPON;
	if( Held & WIIDRC_BUTTON_UP ) Game |= WII_GAME_EXTRA2;
	if( Held & WIIDRC_BUTTON_DOWN ) Game |= WII_GAME_EXTRA3;
	if( Held & WIIDRC_BUTTON_LEFT ) Game |= WII_GAME_EXTRA4;
	if( Held & WIIDRC_BUTTON_RIGHT ) Game |= WII_GAME_EXTRA5;

	if( Held & (WIIDRC_BUTTON_A|WIIDRC_BUTTON_ZR) ) Menu |= WII_MENU_CLICK;
	if( Held & (WIIDRC_BUTTON_B|WIIDRC_BUTTON_PLUS) ) Menu |= WII_MENU_BACK;
	if( Held & WIIDRC_BUTTON_X ) Menu |= WII_MENU_ENTER;
	if( Held & WIIDRC_BUTTON_Y ) Menu |= WII_MENU_RIGHTCLICK;
	if( Held & WIIDRC_BUTTON_UP ) Menu |= WII_MENU_UP;
	if( Held & WIIDRC_BUTTON_DOWN ) Menu |= WII_MENU_DOWN;
	if( Held & WIIDRC_BUTTON_LEFT ) Menu |= WII_MENU_LEFT;
	if( Held & WIIDRC_BUTTON_RIGHT ) Menu |= WII_MENU_RIGHT;
}

static void WiiAddPADButtons( const FWiiRawPAD& Pad, DWORD& Game, DWORD& Menu )
{
	if( (Pad.Held & PAD_TRIGGER_R) || Pad.TriggerR>100 ) Game |= WII_GAME_FIRE;
	if( (Pad.Held & PAD_TRIGGER_L) || Pad.TriggerL>100 ) Game |= WII_GAME_ALTFIRE;
	if( Pad.Held & PAD_BUTTON_A ) Game |= WII_GAME_JUMP;
	if( Pad.Held & PAD_BUTTON_B ) Game |= WII_GAME_CROUCH;
	if( Pad.Held & PAD_TRIGGER_Z ) Game |= WII_GAME_EXTRA1;
	if( Pad.Held & PAD_BUTTON_LEFT ) Game |= WII_GAME_EXTRA2;
	if( Pad.Held & PAD_BUTTON_DOWN ) Game |= WII_GAME_EXTRA4;
	if( Pad.Held & PAD_BUTTON_UP ) Game |= WII_GAME_SCORES;
	if( Pad.Held & PAD_BUTTON_START ) Game |= WII_GAME_MENU;
	if( Pad.Held & PAD_BUTTON_X ) Game |= WII_GAME_NEXTWEAPON;
	if( Pad.Held & PAD_BUTTON_Y ) Game |= WII_GAME_PREVWEAPON;
	if( Pad.Held & PAD_BUTTON_RIGHT ) Game |= WII_GAME_EXTRA3;

	if( (Pad.Held & PAD_BUTTON_A) || (Pad.Held & PAD_TRIGGER_R) || Pad.TriggerR>100 ) Menu |= WII_MENU_CLICK;
	if( (Pad.Held & PAD_BUTTON_B) || (Pad.Held & PAD_BUTTON_START) ) Menu |= WII_MENU_BACK;
	if( Pad.Held & PAD_BUTTON_X ) Menu |= WII_MENU_ENTER;
	if( Pad.Held & PAD_BUTTON_Y ) Menu |= WII_MENU_RIGHTCLICK;
	if( Pad.Held & PAD_BUTTON_UP ) Menu |= WII_MENU_UP;
	if( Pad.Held & PAD_BUTTON_DOWN ) Menu |= WII_MENU_DOWN;
	if( Pad.Held & PAD_BUTTON_LEFT ) Menu |= WII_MENU_LEFT;
	if( Pad.Held & PAD_BUTTON_RIGHT ) Menu |= WII_MENU_RIGHT;
}

void WiiInputMerge( const FWiiRawPads& Raw, FWiiPadFrame& Frame )
{
	guard(WiiInputMerge);
	appMemzero( &Frame, sizeof(Frame) );
	FLOAT BestMove = 0.f;
	FLOAT BestLook = 0.f;
	UBOOL FoundPointer = 0;

	for( INT Channel=0; Channel<4; ++Channel )
	{
		const FWiiRawWiimote& Pad = Raw.Wiimote[Channel];
		if( !Pad.Connected )
			continue;

		DWORD Held = Pad.Held & 0x0000ffffu;
		if( Pad.Expansion==WII_EXP_NUNCHUK )
			Held |= Pad.Held & 0x00030000u;
		else if( Pad.Expansion==WII_EXP_CLASSIC )
			Held |= Pad.Held & 0xffff0000u;
		WiiAddWiimoteButtons( Held, Frame.GameButtons, Frame.MenuButtons );

		if( Pad.Expansion==WII_EXP_NUNCHUK )
		{
			if( Held & WPAD_NUNCHUK_BUTTON_C ) Frame.GameButtons |= WII_GAME_JUMP;
			if( Held & WPAD_NUNCHUK_BUTTON_Z ) Frame.GameButtons |= WII_GAME_CROUCH;
			FLOAT X, Y, Length;
			WiiPolarStick( Pad.NunchukMag, Pad.NunchukAng, X, Y, Length );
			WiiSelectStick( X, Y, Length, Frame.MoveX, Frame.MoveY, BestMove );
		}
		else if( Pad.Expansion==WII_EXP_CLASSIC )
		{
			WiiAddClassicButtons( Held, Frame.GameButtons, Frame.MenuButtons );
			FLOAT X, Y, Length;
			WiiPolarStick( Pad.ClassicLeftMag, Pad.ClassicLeftAng, X, Y, Length );
			WiiSelectStick( X, Y, Length, Frame.MoveX, Frame.MoveY, BestMove );
			WiiPolarStick( Pad.ClassicRightMag, Pad.ClassicRightAng, X, Y, Length );
			WiiSelectStick( X, Y, Length, Frame.LookX, Frame.LookY, BestLook );
		}

		if( !FoundPointer && Pad.Expansion!=WII_EXP_CLASSIC )
		{
			FoundPointer = 1;
			if( Pad.IRValid && Pad.IRX==Pad.IRX && Pad.IRY==Pad.IRY )
			{
				Frame.IRValid = Frame.IROnScreen = 1;
				Frame.IRX = Pad.IRX;
				Frame.IRY = Pad.IRY;
			}
			else if( Pad.IRSmoothValid && Pad.IRSX==Pad.IRSX && Pad.IRSY==Pad.IRSY )
			{
				FLOAT XS = Pad.IRAspect==WIIUSE_ASPECT_16_9 ? 660.f : 560.f;
				FLOAT YS = Pad.IRAspect==WIIUSE_ASPECT_16_9 ? 370.f : 420.f;
				Frame.IRValid = 1;
				Frame.IRX = ((Pad.IRSX-Pad.IROffsetX)-(1024.f-XS)*0.5f)/XS*640.f;
				Frame.IRY = ((Pad.IRSY-Pad.IROffsetY)-(768.f-YS)*0.5f)/YS*480.f;
			}
		}
	}

	for( INT Channel=0; Channel<4; ++Channel )
	{
		const FWiiRawPAD& Pad = Raw.PAD[Channel];
		if( !Pad.Connected )
			continue;

		WiiAddPADButtons( Pad, Frame.GameButtons, Frame.MenuButtons );
		FLOAT X, Y, Length;
		WiiRadialStick( Pad.StickX, Pad.StickY, 72.f, X, Y, Length );
		WiiSelectStick( X, Y, Length, Frame.MoveX, Frame.MoveY, BestMove );
		WiiRadialStick( Pad.SubStickX, Pad.SubStickY, 64.f, X, Y, Length );
		WiiSelectStick( X, Y, Length, Frame.LookX, Frame.LookY, BestLook );
	}

	if( Raw.DRC.Connected )
	{
		WiiAddDRCButtons( Raw.DRC.Held, Frame.GameButtons, Frame.MenuButtons );
		// libwiidrc sticks reach about +-75, up is positive like the GC pad.
		FLOAT X, Y, Length;
		WiiRadialStick( Raw.DRC.StickX, Raw.DRC.StickY, 72.f, X, Y, Length );
		WiiSelectStick( X, Y, Length, Frame.MoveX, Frame.MoveY, BestMove );
		WiiRadialStick( Raw.DRC.SubStickX, Raw.DRC.SubStickY, 72.f, X, Y, Length );
		WiiSelectStick( X, Y, Length, Frame.LookX, Frame.LookY, BestLook );
	}
	unguard;
}

INT WiiInputScaleIRMouseDelta( FLOAT Delta, FLOAT DeadZone, FLOAT Sensitivity, FLOAT MaxDelta )
{
	guard(WiiInputScaleIRMouseDelta);
	if( !(Delta==Delta) )
	{
		return 0;
	}
	if( fabsf(Delta)<WiiNonnegative(DeadZone) )
	{
		return 0;
	}
	INT Result = (INT)WiiClamp( Delta*WiiNonnegative(Sensitivity), -WiiNonnegative(MaxDelta), WiiNonnegative(MaxDelta) );
	return Result;
	unguard;
}

static INT WiiNormalizePitch( INT Pitch )
{
	return ((Pitch+32768)&65535)-32768;
}

void WiiInputApplyIRRotation( INT BaseYaw, INT BasePitch, FLOAT NX, FLOAT NY, FLOAT YawRange, FLOAT PitchRange, UBOOL Invert, INT& AppliedYaw, INT& AppliedPitch, INT& OutYaw, INT& OutPitch )
{
	guard(WiiInputApplyIRRotation);
	INT WantedYaw = (INT)(NX*YawRange*(65536.f/360.f));
	FLOAT InvertScale = Invert!=0 ? -1.f : 1.f;
	INT WantedPitch = (INT)(-NY*PitchRange*InvertScale*(65536.f/360.f));
	INT PreviousAppliedYaw = AppliedYaw;
	INT SignedBasePitch = WiiNormalizePitch(BasePitch);
	INT UnappliedPitch = WiiNormalizePitch(SignedBasePitch-AppliedPitch);
	INT ClampedPitch = WiiNormalizePitch(UnappliedPitch+WantedPitch);
	ClampedPitch = Clamp( ClampedPitch, -16384, 18000 );
	AppliedYaw = WantedYaw;
	AppliedPitch = ClampedPitch-UnappliedPitch;
	OutYaw = (BaseYaw+WantedYaw-PreviousAppliedYaw) & 65535;
	OutPitch = ClampedPitch & 65535;
	unguard;
}

enum EWiiInputMode
{
	WII_MODE_UNKNOWN,
	WII_MODE_GAME,
	WII_MODE_MENU,
	WII_MODE_TYPING
};

// One Quake 3 count turns 0.11 degree; one UT count at MouseX speed 6 and sensitivity 3 turns 0.152.
static const FLOAT GIRCountScale = 0.724f;

static UViewport* GInputOwner = NULL;
static UBOOL GInputUpdating = 0;
static EWiiInputMode GInputMode = WII_MODE_UNKNOWN;
static BYTE GHeldKeys[IK_MAX];
static BYTE GUSBKeyDown[256];
static INT GUSBKeyRefs[IK_MAX];
static BYTE GUSBMouseButtons = 0;
static INT GUSBRepeatKeyCode = -1;
static INT GUSBRepeatInputKey = 0;
static INT GUSBRepeatChar = 0;
static FLOAT GUSBRepeatTimer = 0.f;
static EWiiInputMode GUSBRepeatMode = WII_MODE_UNKNOWN;
static UBOOL GUSBMouseSentX = 0;
static UBOOL GUSBMouseSentY = 0;
static DOUBLE GUSBMouseLastX = 0.0;
static DOUBLE GUSBMouseLastY = 0.0;
static DWORD GSuppressedWiimote[4];
static _WORD GSuppressedPAD[4];
static _WORD GSuppressedDRC;
static FWiiRawPads GLastRaw;
static FLOAT GMenuRepeat[4];
static UBOOL GBotStepHeld[2];
static FLOAT GBotStepRepeat[2];
static UBOOL GIRAcquired = 0;
static UBOOL GLastIRValid = 0;
static FLOAT GLastIRX = 0.f;
static FLOAT GLastIRY = 0.f;
static APlayerPawn* GIRActor = NULL;
static INT GIRAppliedYaw = 0;
static INT GIRAppliedPitch = 0;
static DOUBLE GLastInputTime = 0.0;
static FLOAT GAxisState[4];
static INT GMoveAxisDir[2];

// UT dodges on two quick sign edges of aStrafe/aBaseY. A direction stays held until the stick is back in the
// deadzone or clearly pushed the other way, so thumb wobble while running cannot fake a second press.
static FLOAT WiiLatchMoveAxis( FLOAT Value, FLOAT Length, INT& Dir )
{
	if( !(Length>0.f) )
	{
		Dir = 0;
		return 0.f;
	}
	if( fabsf(Value) > Length*0.25f )
		Dir = Value>0.f ? 1 : -1;
	if( !Dir )
		return 0.f;
	// A tiny value keeps the sign held without moving the player.
	return (Value>0.f)==(Dir>0) && Value!=0.f ? Value : Dir*0.001f;
}

static void WiiInputEvent( UEngine* Engine, UViewport* Viewport, INT Key, EInputAction Action, FLOAT Delta=0.f )
{
#if defined(UT99WII_INPUT_TEST) || defined(UT99WII_NET_TEST)
	if( Key>0 && Key<IK_MAX && Action>=IST_None && Action<IST_MAX )
	{
		GTestEvents[Key][Action] = 1;
		if( GTestEventCounts[Key][Action]<255 )
			++GTestEventCounts[Key][Action];
		GTestDeltas[Key][Action] = Delta;
	}
#endif
	if( Engine && Viewport && Key>0 )
		Engine->InputEvent( Viewport, (EInputKey)Key, Action, Delta );
}

static void WiiUSBInputAddReference( UEngine* Engine, UViewport* Viewport, INT Key )
{
	if( Key<=0 || Key>=IK_MAX )
		return;
	if( !GHeldKeys[Key] && !GUSBKeyRefs[Key] )
		WiiInputEvent( Engine, Viewport, Key, IST_Press );
	++GUSBKeyRefs[Key];
}

static void WiiUSBInputRemoveReference( UEngine* Engine, UViewport* Viewport, INT Key )
{
	if( Key<=0 || Key>=IK_MAX || !GUSBKeyRefs[Key] )
		return;
	--GUSBKeyRefs[Key];
	if( !GHeldKeys[Key] && !GUSBKeyRefs[Key] )
		WiiInputEvent( Engine, Viewport, Key, IST_Release );
}

static void WiiUSBInputRepeatCancel()
{
	GUSBRepeatKeyCode = -1;
	GUSBRepeatInputKey = 0;
	GUSBRepeatChar = 0;
	GUSBRepeatTimer = 0.f;
	GUSBRepeatMode = WII_MODE_UNKNOWN;
}

static void WiiUSBInputReleaseKeyboard( UEngine* Engine, UViewport* Viewport )
{
	for( INT KeyCode=0; KeyCode<ARRAY_COUNT(GUSBKeyDown); ++KeyCode )
	{
		INT Key = GUSBKeyDown[KeyCode];
		if( Key )
		{
			GUSBKeyDown[KeyCode] = 0;
			WiiUSBInputRemoveReference( Engine, Viewport, Key );
		}
	}
}

static void WiiUSBInputSetMouseButtons( UEngine* Engine, UViewport* Viewport, BYTE Buttons )
{
	static const INT MouseKeys[3] = { IK_LeftMouse, IK_RightMouse, IK_MiddleMouse };
	Buttons &= 7;
	for( INT Button=0; Button<3; ++Button )
	{
		BYTE Mask = 1<<Button;
		if( (GUSBMouseButtons&Mask)==(Buttons&Mask) )
			continue;
		if( Buttons&Mask )
			WiiUSBInputAddReference( Engine, Viewport, MouseKeys[Button] );
		else
			WiiUSBInputRemoveReference( Engine, Viewport, MouseKeys[Button] );
	}
	GUSBMouseButtons = Buttons;
}

static void WiiUSBInputReleaseAll( UEngine* Engine, UViewport* Viewport )
{
	WiiUSBInputReleaseKeyboard( Engine, Viewport );
	WiiUSBInputSetMouseButtons( Engine, Viewport, 0 );
	WiiUSBInputRepeatCancel();
}

static UBOOL WiiUSBInputRepeatable( INT Key )
{
	if( Key<=0 || Key>=IK_MAX || Key==IK_Shift || Key==IK_Ctrl || Key==IK_Alt
	|| Key==IK_CapsLock || Key==IK_NumLock || Key==IK_ScrollLock
	|| Key==IK_Escape || Key==IK_Enter || Key==IK_Tab || Key==IK_Tilde )
		return 0;
	return Key<IK_F1 || Key>IK_F24;
}

static INT WiiUSBInputSaturateAdd( INT A, INT B )
{
	if( B>0 && A>INT_MAX-B )
		return INT_MAX;
	if( B<0 && A<INT_MIN-B )
		return INT_MIN;
	return A+B;
}

static void WiiUSBInputFlushMotion( UEngine* Engine, UViewport* Viewport, EWiiInputMode Mode, INT& DX, INT& DY, DOUBLE Now )
{
	if( Mode==WII_MODE_GAME || Mode==WII_MODE_MENU )
	{
		if( DX )
		{
			WiiInputEvent( Engine, Viewport, IK_MouseX, IST_Axis, (FLOAT)DX );
			GUSBMouseSentX = 1;
			GUSBMouseLastX = Now;
		}
		if( DY )
		{
			WiiInputEvent( Engine, Viewport, IK_MouseY, IST_Axis, -(FLOAT)DY );
			GUSBMouseSentY = 1;
			GUSBMouseLastY = Now;
		}
	}
	DX = DY = 0;
}

static EWiiInputMode WiiInputGetMode( UWiiViewport* Viewport );

static void WiiUSBInputProcessEvent( UEngine* Engine, UWiiViewport* Viewport, const FWiiUSBEvent& Event, DOUBLE Now, UBOOL DropMotion, EWiiInputMode& MotionMode, INT& PendingDX, INT& PendingDY )
{
	EWiiInputMode Mode = WiiInputGetMode( Viewport );
	if( Mode!=MotionMode )
	{
		WiiUSBInputFlushMotion( Engine, Viewport, MotionMode, PendingDX, PendingDY, Now );
		MotionMode = Mode;
		WiiUSBInputRepeatCancel();
	}

	if( Event.Type==KEY_PRESS )
	{
		WiiUSBInputRepeatCancel();
		INT Key = WiiUSBKeyToInput( Event.KeyCode, Event.Modifiers );
		if( Key && !GUSBKeyDown[Event.KeyCode] )
		{
			GUSBKeyDown[Event.KeyCode] = (BYTE)Key;
			WiiUSBInputAddReference( Engine, Viewport, Key );
		}
		INT Character = WiiUSBKeyToChar( Event.Symbol, Event.Modifiers );
		if( Character && Engine )
			Engine->Key( Viewport, (EInputKey)Character );
		EWiiInputMode AfterMode = WiiInputGetMode( Viewport );
		if( AfterMode!=Mode )
		{
			WiiUSBInputFlushMotion( Engine, Viewport, MotionMode, PendingDX, PendingDY, Now );
			MotionMode = AfterMode;
			WiiUSBInputRepeatCancel();
		}
		else if( (Mode==WII_MODE_MENU || Mode==WII_MODE_TYPING) && WiiUSBInputRepeatable(Key) )
		{
			GUSBRepeatKeyCode = Event.KeyCode;
			GUSBRepeatInputKey = Key;
			GUSBRepeatChar = Character;
			GUSBRepeatTimer = 0.5f;
			GUSBRepeatMode = Mode;
		}
	}
	else if( Event.Type==KEY_RELEASE )
	{
		INT Key = GUSBKeyDown[Event.KeyCode];
		if( Key )
		{
			GUSBKeyDown[Event.KeyCode] = 0;
			WiiUSBInputRemoveReference( Engine, Viewport, Key );
		}
		if( GUSBRepeatKeyCode==Event.KeyCode )
			WiiUSBInputRepeatCancel();
	}
	else if( Event.Type==KEYBOARD_GONE )
	{
		WiiUSBInputReleaseKeyboard( Engine, Viewport );
		WiiUSBInputRepeatCancel();
	}
	else if( Event.Type==MOUSE )
	{
		if( !DropMotion && (Mode==WII_MODE_GAME || Mode==WII_MODE_MENU) )
		{
			PendingDX = WiiUSBInputSaturateAdd( PendingDX, Event.DX );
			PendingDY = WiiUSBInputSaturateAdd( PendingDY, Event.DY );
		}
		if( (Event.Buttons&7)!=GUSBMouseButtons )
			WiiUSBInputFlushMotion( Engine, Viewport, Mode, PendingDX, PendingDY, Now );
		WiiUSBInputSetMouseButtons( Engine, Viewport, Event.Buttons );
		if( Event.DZ )
		{
			WiiInputEvent( Engine, Viewport, IK_MouseW, IST_Axis, (FLOAT)Event.DZ );
			INT Steps = Event.DZ>8 ? 8 : Event.DZ<-8 ? 8 : Event.DZ>0 ? Event.DZ : -Event.DZ;
			INT WheelKey = Event.DZ>0 ? IK_MouseWheelUp : IK_MouseWheelDown;
			for( INT Step=0; Step<Steps; ++Step )
			{
				WiiInputEvent( Engine, Viewport, WheelKey, IST_Press );
				WiiInputEvent( Engine, Viewport, WheelKey, IST_Release );
			}
		}
	}

	EWiiInputMode AfterMode = WiiInputGetMode( Viewport );
	if( AfterMode!=MotionMode )
	{
		WiiUSBInputFlushMotion( Engine, Viewport, MotionMode, PendingDX, PendingDY, Now );
		MotionMode = AfterMode;
		WiiUSBInputRepeatCancel();
	}
}

static void WiiUSBInputProcessEvents( UEngine* Engine, UWiiViewport* Viewport, DOUBLE Now, UBOOL DropMotion )
{
	EWiiInputMode MotionMode = WiiInputGetMode( Viewport );
	INT PendingDX = 0;
	INT PendingDY = 0;
	FWiiUSBEvent Event;
	while( WiiUSBInputGetEvent(Event) )
		WiiUSBInputProcessEvent( Engine, Viewport, Event, Now, DropMotion, MotionMode, PendingDX, PendingDY );
	WiiUSBInputFlushMotion( Engine, Viewport, MotionMode, PendingDX, PendingDY, Now );
	if( WiiUSBInputTakeOverflow() )
		WiiUSBInputReleaseAll( Engine, Viewport );
	if( !WiiUSBInputMouseConnected() )
		WiiUSBInputSetMouseButtons( Engine, Viewport, 0 );
}

static void WiiUSBInputRepeatUpdate( UEngine* Engine, UWiiViewport* Viewport, EWiiInputMode Mode, FLOAT DeltaTime )
{
	if( GUSBRepeatKeyCode<0 )
		return;
	Mode = WiiInputGetMode( Viewport );
	if( Mode!=GUSBRepeatMode || (Mode!=WII_MODE_MENU && Mode!=WII_MODE_TYPING) )
	{
		WiiUSBInputRepeatCancel();
		return;
	}
	GUSBRepeatTimer -= DeltaTime;
	for( INT Count=0; GUSBRepeatTimer<=0.f && Count<2; ++Count )
	{
		WiiInputEvent( Engine, Viewport, GUSBRepeatInputKey, IST_Press );
		if( GUSBRepeatChar && Engine )
			Engine->Key( Viewport, (EInputKey)GUSBRepeatChar );
		GUSBRepeatTimer += 0.033f;
		if( WiiInputGetMode(Viewport)!=GUSBRepeatMode )
		{
			WiiUSBInputRepeatCancel();
			break;
		}
	}
}

static void WiiReleaseAllKeys( UEngine* Engine, UViewport* Viewport )
{
	for( INT Key=1; Key<IK_MAX; ++Key )
		if( GHeldKeys[Key] )
		{
			GHeldKeys[Key] = 0;
			if( !GUSBKeyRefs[Key] )
				WiiInputEvent( Engine, Viewport, Key, IST_Release );
		}
}

static UBOOL WiiInputReadFloatField( UObject* Object, const TCHAR* Name, FLOAT& Value )
{
	if( !Object )
		return 0;
	for( TFieldIterator<UFloatProperty> It(Object->GetClass()); It; ++It )
		if( appStricmp(It->GetName(),Name)==0 )
		{
			Value = *(FLOAT*)((BYTE*)Object+It->Offset);
			return 1;
		}
	return 0;
}

static FLOAT WiiInputMouseScale( UConsole* Console )
{
	FLOAT Value = 1.f;
	if( WiiInputReadFloatField(Console,TEXT("MouseScale"),Value) && Value>0.01f && Value==Value )
		return Value;
	return 1.f;
}

// Pointer position in GUI units (IK_MouseX/Y deltas move it) and the GUI scale from the root window.
static UBOOL WiiInputReadMenuCursor( UConsole* Console, FLOAT& MouseX, FLOAT& MouseY, FLOAT& GUIScale )
{
	MouseX = MouseY = 0.f;
	GUIScale = 1.f;
	if( !WiiInputReadFloatField(Console,TEXT("MouseX"),MouseX) || !WiiInputReadFloatField(Console,TEXT("MouseY"),MouseY) )
		return 0;
	UObject* Root = NULL;
	if( Console )
		for( TFieldIterator<UObjectProperty> It(Console->GetClass()); It; ++It )
			if( appStricmp(It->GetName(),TEXT("Root"))==0 )
			{
				Root = *(UObject**)((BYTE*)Console+It->Offset);
				break;
			}
	FLOAT Scale = 0.f;
	if( WiiInputReadFloatField(Root,TEXT("GUIScale"),Scale) && Scale>0.01f && Scale==Scale )
		GUIScale = Scale;
	return 1;
}

static UProperty* WiiInputFindProperty( UObject* Object, UClass* Type, const TCHAR* Name );

// Called for every menu string, so the property lookups are kept per class.
FLOAT WiiInputMenuScale( UViewport* Viewport )
{
	static UClass* ConsoleClass = NULL;
	static UClass* RootClass = NULL;
	static UProperty* RootProp = NULL;
	static UProperty* ScaleProp = NULL;
	UObject* Console = Viewport ? Viewport->Console : NULL;
	if( !Console )
		return 1.f;
	if( Console->GetClass()!=ConsoleClass )
	{
		ConsoleClass = Console->GetClass();
		RootProp = WiiInputFindProperty( Console, UObjectProperty::StaticClass(), TEXT("Root") );
	}
	UObject* Root = RootProp ? *(UObject**)((BYTE*)Console+RootProp->Offset) : NULL;
	if( !Root )
		return 1.f;
	if( Root->GetClass()!=RootClass )
	{
		RootClass = Root->GetClass();
		ScaleProp = WiiInputFindProperty( Root, UFloatProperty::StaticClass(), TEXT("GUIScale") );
	}
	return ScaleProp ? *(FLOAT*)((BYTE*)Root+ScaleProp->Offset) : 1.f;
}

static UProperty* WiiInputFindProperty( UObject* Object, UClass* Type, const TCHAR* Name )
{
	if( !Object )
		return NULL;
	for( TFieldIterator<UProperty> It(Object->GetClass()); It; ++It )
		if( It->IsA(Type) && appStricmp(It->GetName(),Name)==0 )
			return *It;
	return NULL;
}

static UObject* WiiInputReadObjectField( UObject* Object, const TCHAR* Name )
{
	UProperty* Prop = WiiInputFindProperty( Object, UObjectProperty::StaticClass(), Name );
	return Prop ? *(UObject**)((BYTE*)Object+Prop->Offset) : NULL;
}

static UBOOL WiiInputReadBoolField( UObject* Object, const TCHAR* Name )
{
	UBoolProperty* Prop = (UBoolProperty*)WiiInputFindProperty( Object, UBoolProperty::StaticClass(), Name );
	return Prop && (*(BITFIELD*)((BYTE*)Object+Prop->Offset) & Prop->BitMask)!=0;
}

static UBOOL WiiInputCallStringFunction( UObject* Object, const TCHAR* Name, const TCHAR* Value )
{
	UFunction* Function = Object ? Object->FindFunction( FName(Name,FNAME_Find) ) : NULL;
	if( !Function || !Function->ParmsSize )
		return 0;
	UProperty* First = NULL;
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags&CPF_Parm); ++It )
		if( !First )
			First = *It;
	if( !First || !First->IsA(UStrProperty::StaticClass()) )
		return 0;
	// Optional parameters after the first stay zero, as an omitted optional argument.
	BYTE* Parms = (BYTE*)appAlloca( Function->ParmsSize );
	appMemzero( Parms, Function->ParmsSize );
	*(FString*)(Parms+First->Offset) = Value;
	Object->ProcessEvent( Function, Parms );
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags&CPF_Parm); ++It )
		It->DestroyValue( Parms+It->Offset );
	return 1;
}

// D-pad left/right on the hovered UWindow bot count field steps its value, as a pad cannot type digits.
static UBOOL WiiInputStepBotCount( UViewport* Viewport, INT Direction )
{
	UObject* Root = WiiInputReadObjectField( Viewport ? Viewport->Console : NULL, TEXT("Root") );
	UObject* Window = WiiInputReadObjectField( Root, TEXT("MouseWindow") );
	UObject* Control = NULL;
	for( INT Depth=0; Window && Depth<2 && !Control; ++Depth, Window=WiiInputReadObjectField(Window,TEXT("ParentWindow")) )
		if( WiiInputReadObjectField(Window,TEXT("EditBox")) )
			Control = Window;
	if( !Control )
		return 0;
	UObject* Owner = WiiInputReadObjectField( Control, TEXT("NotifyWindow") );
	if( !Owner || WiiInputReadObjectField(Owner,TEXT("NumBotsEdit"))!=Control )
		Owner = WiiInputReadObjectField( Control, TEXT("ParentWindow") );
	if( !Owner || WiiInputReadObjectField(Owner,TEXT("NumBotsEdit"))!=Control )
		return 0;

	UObject* EditBox = WiiInputReadObjectField( Control, TEXT("EditBox") );
	UProperty* ValueProp = WiiInputFindProperty( EditBox, UStrProperty::StaticClass(), TEXT("Value") );
	if( !ValueProp || !WiiInputReadBoolField(EditBox,TEXT("bNumericOnly")) )
		return 0;
	INT MaxValue = 99;
	UProperty* MaxLengthProp = WiiInputFindProperty( EditBox, UIntProperty::StaticClass(), TEXT("MaxLength") );
	if( MaxLengthProp )
	{
		INT MaxLength = *(INT*)((BYTE*)EditBox+MaxLengthProp->Offset);
		if( MaxLength>0 && MaxLength<9 )
			for( MaxValue=9; --MaxLength>0; )
				MaxValue = MaxValue*10+9;
	}
#ifdef PLATFORM_WII
	MaxValue = Min( MaxValue, WII_MAX_BOTS );
#endif
	INT Value = appAtoi( **(FString*)((BYTE*)EditBox+ValueProp->Offset) );
	INT NewValue = Clamp( Value+Direction, 0, MaxValue );
	if( NewValue==Value )
		return 1;
	if( !WiiInputCallStringFunction( Control, TEXT("SetValue"), *FString::Printf(TEXT("%i"),NewValue) ) )
		return 0;
	// The owner's Notify may skip DE_Change before it is initialized; NumBotsChanged applies the count either way.
	UFunction* Changed = Owner->FindFunction( FName(TEXT("NumBotsChanged"),FNAME_Find) );
	if( Changed && !Changed->ParmsSize )
		Owner->ProcessEvent( Changed, NULL );
	return 1;
}

// Maps the Wiimote point (640x480 sensor space) onto the viewport, inside the safe area.
static void WiiInputPointerToViewport( UViewport* Viewport, FLOAT IRX, FLOAT IRY, FLOAT& X, FLOAT& Y )
{
	INT SafeX, SafeY, SafeWidth, SafeHeight;
	WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
	FLOAT EfbWidth = (FLOAT)WiiVideoGetEfbWidth();
	FLOAT EfbHeight = (FLOAT)WiiVideoGetEfbHeight();
	X = ((IRX/640.f)*EfbWidth - SafeX) * (FLOAT)Viewport->SizeX / (FLOAT)SafeWidth;
	Y = ((IRY/480.f)*EfbHeight - SafeY) * (FLOAT)Viewport->SizeY / (FLOAT)SafeHeight;
}

static EWiiInputMode WiiInputGetMode( UWiiViewport* Viewport )
{
	static const FName NAME_UWindow( TEXT("UWindow") );
	static const FName NAME_Menuing( TEXT("Menuing") );
	static const FName NAME_EndMenuing( TEXT("EndMenuing") );
	static const FName NAME_MenuTyping( TEXT("MenuTyping") );
	static const FName NAME_KeyMenuing( TEXT("KeyMenuing") );
	static const FName NAME_Typing( TEXT("Typing") );
	if( Viewport->Actor && Viewport->Actor->bShowMenu!=0 )
		return WII_MODE_MENU;
	UConsole* Console = Viewport->Console;
	if( Console && Console->GetStateFrame() && Console->GetStateFrame()->StateNode )
	{
		FName State = Console->GetStateFrame()->StateNode->GetFName();
		if( State==NAME_UWindow || State==NAME_Menuing || State==NAME_EndMenuing || State==NAME_MenuTyping || State==NAME_KeyMenuing )
			return WII_MODE_MENU;
		if( State==NAME_Typing )
			return WII_MODE_TYPING;
	}
	return WII_MODE_GAME;
}

static UBOOL WiiInputIsPollingCustomizeWindow()
{
	for( FObjectIterator It; It; ++It )
	{
		UObject* Object = *It;
		UBOOL IsCustomize = 0;
		for( UClass* Class=Object->GetClass(); Class; Class=Class->GetSuperClass() )
			if( appStricmp(Class->GetName(),TEXT("UMenuCustomizeClientWindow"))==0 )
			{
				IsCustomize = 1;
				break;
			}
		if( !IsCustomize )
			continue;

		for( TFieldIterator<UBoolProperty> Prop(Object->GetClass()); Prop; ++Prop )
			if( appStricmp(Prop->GetName(),TEXT("bPolling"))==0 )
				if( (*(BITFIELD*)((BYTE*)Object+Prop->Offset) & Prop->BitMask)!=0 )
					return 1;
	}
	return 0;
}

static UBOOL WiiInputBuildDownRaw( const FWiiRawPads& Raw, FWiiRawPads& Down )
{
	appMemzero( &Down, sizeof(Down) );
	UBOOL AnyDown = 0;
	for( INT Channel=0; Channel<4; ++Channel )
	{
		const FWiiRawWiimote& Now = Raw.Wiimote[Channel];
		const FWiiRawWiimote& Before = GLastRaw.Wiimote[Channel];
		if( !Now.Connected )
			continue;
		Down.Wiimote[Channel].Connected = 1;
		Down.Wiimote[Channel].Expansion = Now.Expansion;
		Down.Wiimote[Channel].Held = Now.Held & ~(Before.Connected ? Before.Held : 0u);
		AnyDown |= Down.Wiimote[Channel].Held!=0;
	}
	for( INT Channel=0; Channel<4; ++Channel )
	{
		const FWiiRawPAD& Now = Raw.PAD[Channel];
		const FWiiRawPAD& Before = GLastRaw.PAD[Channel];
		if( !Now.Connected )
			continue;
		Down.PAD[Channel].Connected = 1;
		Down.PAD[Channel].Held = Now.Held & ~(Before.Connected ? Before.Held : 0u);
		if( Now.TriggerL>100 && (!Before.Connected || Before.TriggerL<=100) )
			Down.PAD[Channel].TriggerL = Now.TriggerL;
		if( Now.TriggerR>100 && (!Before.Connected || Before.TriggerR<=100) )
			Down.PAD[Channel].TriggerR = Now.TriggerR;
		AnyDown |= Down.PAD[Channel].Held!=0 || Down.PAD[Channel].TriggerL>100 || Down.PAD[Channel].TriggerR>100;
	}
	if( Raw.DRC.Connected )
	{
		Down.DRC.Connected = 1;
		Down.DRC.Held = Raw.DRC.Held & (_WORD)~(GLastRaw.DRC.Connected ? GLastRaw.DRC.Held : 0);
		AnyDown |= Down.DRC.Held!=0;
	}
	return AnyDown;
}

static void WiiInputRebindDownButtons( UEngine* Engine, UWiiViewport* Viewport, const FWiiRawPads& Down )
{
	FWiiPadFrame Frame;
	WiiInputMerge( Down, Frame );
	static const DWORD Masks[] =
	{
		WII_GAME_FIRE, WII_GAME_ALTFIRE, WII_GAME_JUMP, WII_GAME_CROUCH,
		WII_GAME_NEXTWEAPON, WII_GAME_PREVWEAPON, WII_GAME_SCORES, WII_GAME_TALK,
		WII_GAME_EXTRA1, WII_GAME_EXTRA2, WII_GAME_EXTRA3, WII_GAME_EXTRA4,
		WII_GAME_EXTRA5, WII_GAME_EXTRA6
	};
	for( INT i=0; i<ARRAY_COUNT(Masks); ++i )
	{
		if( !(Frame.GameButtons&Masks[i]) )
			continue;
		INT Key = i<8 ? IK_Joy1+i : IK_Joy9+(i-8);
		WiiInputEvent( Engine, Viewport, Key, IST_Press );
		WiiInputEvent( Engine, Viewport, Key, IST_Release );
	}
}

static void WiiInputFilterSuppressed( const FWiiRawPads& Raw, FWiiRawPads& Filtered )
{
	Filtered = Raw;
	for( INT Channel=0; Channel<4; ++Channel )
	{
		GSuppressedWiimote[Channel] &= Raw.Wiimote[Channel].Connected ? Raw.Wiimote[Channel].Held : 0;
		_WORD SuppressedPAD = GSuppressedPAD[Channel] & (Raw.PAD[Channel].Connected ? Raw.PAD[Channel].Held : 0);
		if( (GSuppressedPAD[Channel]&PAD_TRIGGER_L) && Raw.PAD[Channel].Connected && Raw.PAD[Channel].TriggerL>100 ) SuppressedPAD |= PAD_TRIGGER_L;
		if( (GSuppressedPAD[Channel]&PAD_TRIGGER_R) && Raw.PAD[Channel].Connected && Raw.PAD[Channel].TriggerR>100 ) SuppressedPAD |= PAD_TRIGGER_R;
		GSuppressedPAD[Channel] = SuppressedPAD;
		Filtered.Wiimote[Channel].Held &= ~GSuppressedWiimote[Channel];
		Filtered.PAD[Channel].Held &= (_WORD)~GSuppressedPAD[Channel];
		if( GSuppressedPAD[Channel] & PAD_TRIGGER_L ) Filtered.PAD[Channel].TriggerL = 0;
		if( GSuppressedPAD[Channel] & PAD_TRIGGER_R ) Filtered.PAD[Channel].TriggerR = 0;
	}
	GSuppressedDRC &= Raw.DRC.Connected ? Raw.DRC.Held : 0;
	Filtered.DRC.Held &= (_WORD)~GSuppressedDRC;
}

static void WiiInputBuildDesiredKeys( EWiiInputMode Mode, const FWiiPadFrame& Frame, BYTE* Desired )
{
	appMemzero( Desired, IK_MAX );
	if( Mode==WII_MODE_GAME )
	{
		static const DWORD Masks[] =
		{
			WII_GAME_FIRE, WII_GAME_ALTFIRE, WII_GAME_JUMP, WII_GAME_CROUCH,
			WII_GAME_NEXTWEAPON, WII_GAME_PREVWEAPON, WII_GAME_SCORES, WII_GAME_TALK,
			WII_GAME_EXTRA1, WII_GAME_EXTRA2, WII_GAME_EXTRA3, WII_GAME_EXTRA4,
			WII_GAME_EXTRA5, WII_GAME_EXTRA6
		};
		for( INT i=0; i<ARRAY_COUNT(Masks); ++i )
			if( Frame.GameButtons & Masks[i] )
				Desired[i<8 ? IK_Joy1+i : IK_Joy9+(i-8)] = 1;
		if( Frame.GameButtons & WII_GAME_MENU )
			Desired[IK_Escape] = 1;
		return;
	}

	if( Mode==WII_MODE_TYPING )
	{
		if( Frame.MenuButtons & (WII_MENU_CLICK|WII_MENU_ENTER) ) Desired[IK_Enter] = 1;
		if( Frame.MenuButtons & WII_MENU_BACK ) Desired[IK_Escape] = 1;
		if( Frame.MenuButtons & WII_MENU_UP ) Desired[IK_Up] = 1;
		if( Frame.MenuButtons & WII_MENU_DOWN ) Desired[IK_Down] = 1;
		return;
	}

	if( Frame.MenuButtons & WII_MENU_CLICK ) Desired[IK_LeftMouse] = 1;
	if( Frame.MenuButtons & WII_MENU_BACK ) Desired[IK_Escape] = 1;
	if( Frame.MenuButtons & WII_MENU_ENTER ) Desired[IK_Enter] = 1;
	if( Frame.MenuButtons & WII_MENU_RIGHTCLICK ) Desired[IK_RightMouse] = 1;
	if( Frame.MenuButtons & WII_MENU_UP ) Desired[IK_Up] = 1;
	if( Frame.MenuButtons & WII_MENU_DOWN ) Desired[IK_Down] = 1;
	if( Frame.MenuButtons & WII_MENU_LEFT ) Desired[IK_Left] = 1;
	if( Frame.MenuButtons & WII_MENU_RIGHT ) Desired[IK_Right] = 1;
}

static void WiiInputApplyDesiredKeys( UEngine* Engine, UWiiViewport* Viewport, BYTE* Desired, FLOAT DeltaTime, EWiiInputMode Mode )
{
	static const INT StepKeys[2] = { IK_Left, IK_Right };
	for( INT i=0; i<2; ++i )
	{
		INT Key = StepKeys[i];
		if( Mode!=WII_MODE_MENU || !Desired[Key] )
		{
			GBotStepHeld[i] = 0;
			continue;
		}
		if( GBotStepHeld[i] )
		{
			Desired[Key] = 0;
			GBotStepRepeat[i] -= DeltaTime;
			if( GBotStepRepeat[i]<=0.f )
			{
				WiiInputStepBotCount( Viewport, i ? 1 : -1 );
				GBotStepRepeat[i] += 0.1f;
			}
		}
		else if( !GHeldKeys[Key] && WiiInputStepBotCount( Viewport, i ? 1 : -1 ) )
		{
			Desired[Key] = 0;
			GBotStepHeld[i] = 1;
			GBotStepRepeat[i] = 0.35f;
		}
	}

	BYTE WasHeld[IK_MAX];
	appMemcpy( WasHeld, GHeldKeys, sizeof(WasHeld) );
	for( INT Key=1; Key<IK_MAX; ++Key )
		if( GHeldKeys[Key] && !Desired[Key] )
		{
			GHeldKeys[Key] = 0;
			if( !GUSBKeyRefs[Key] )
				WiiInputEvent( Engine, Viewport, Key, IST_Release );
		}
	for( INT Key=1; Key<IK_MAX; ++Key )
		if( Desired[Key] && !GHeldKeys[Key] )
		{
			GHeldKeys[Key] = 1;
			if( !GUSBKeyRefs[Key] )
				WiiInputEvent( Engine, Viewport, Key, IST_Press );
		}

	static const INT RepeatKeys[4] = { IK_Up, IK_Down, IK_Left, IK_Right };
	for( INT i=0; i<4; ++i )
	{
		INT Key = RepeatKeys[i];
		UBOOL Repeat = Mode==WII_MODE_MENU || (Mode==WII_MODE_TYPING && i<2);
		if( !Repeat || !Desired[Key] )
		{
			GMenuRepeat[i] = 0.f;
			continue;
		}
		if( !WasHeld[Key] )
		{
			GMenuRepeat[i] = 0.35f;
			continue;
		}
		GMenuRepeat[i] -= DeltaTime;
		if( GMenuRepeat[i]<=0.f )
		{
			WiiInputEvent( Engine, Viewport, Key, IST_Release );
			WiiInputEvent( Engine, Viewport, Key, IST_Press );
			GMenuRepeat[i] += 0.1f;
		}
	}
}

static FLOAT WiiInputGetSetting( FLOAT UWiiInput::*Property, FLOAT DefaultValue )
{
	UClass* Class = UWiiInput::StaticClass();
	UWiiInput* Settings = Class ? (UWiiInput*)Class->GetDefaultObject() : NULL;
	return Settings ? WiiNonnegative(Settings->*Property) : DefaultValue;
}

// Called by UCanvas::execDrawTile. UWindow draws its cursor at pointer minus hotspot; scale about the pointer.
void WiiInputScaleMenuCursor( UViewport* Viewport, UTexture* Texture, FLOAT OrgX, FLOAT OrgY, FLOAT& X, FLOAT& Y, FLOAT& XL, FLOAT& YL )
{
	guard(WiiInputScaleMenuCursor);
	if( !Viewport || !Viewport->Console || !Texture || appStrnicmp(Texture->GetName(),TEXT("Mouse"),5)!=0 )
		return;
	UObject* Package = Texture->GetOuter();
	if( !Package || appStricmp(Package->GetName(),TEXT("UWindow"))!=0 )
		return;
	FLOAT Scale = WiiInputGetSetting( &UWiiInput::MenuCursorScale, 1.5f );
	if( Scale<=1.f )
		return;
	FLOAT MouseX, MouseY, GUIScale;
	if( !WiiInputReadMenuCursor(Viewport->Console,MouseX,MouseY,GUIScale) )
		return;
	FLOAT PivotX = OrgX + MouseX*GUIScale;
	FLOAT PivotY = OrgY + MouseY*GUIScale;
	X = PivotX - (PivotX-X)*Scale;
	Y = PivotY - (PivotY-Y)*Scale;
	XL *= Scale;
	YL *= Scale;
	unguard;
}

void WiiInputUpdate( UEngine* Engine, UWiiViewport* Viewport, UBOOL Reset )
{
	guard(WiiInputUpdate);
	if( Reset )
	{
		GAxisState[0] = GAxisState[1] = GAxisState[2] = GAxisState[3] = 0.f;
		GMoveAxisDir[0] = GMoveAxisDir[1] = 0;
		return;
	}
	if( GInputUpdating || !Viewport )
	{
		return;
	}

	GInputUpdating = 1;
	FWiiRawPads Raw;
	WiiInputReadHardware( Raw );
	EWiiInputMode Mode = WiiInputGetMode( Viewport );
	UBOOL ModeChanged = Mode!=GInputMode || GInputOwner!=Viewport;
	if( ModeChanged )
	{
		if( GInputMode==WII_MODE_GAME && Mode!=WII_MODE_GAME && Viewport->Actor && Viewport->Input )
			Viewport->Input->ResetInput();
		WiiUSBInputRepeatCancel();
		WiiReleaseAllKeys( Engine, Viewport );
		for( INT Channel=0; Channel<4; ++Channel )
		{
			GSuppressedWiimote[Channel] = Raw.Wiimote[Channel].Connected ? Raw.Wiimote[Channel].Held : 0;
			GSuppressedPAD[Channel] = Raw.PAD[Channel].Connected ? Raw.PAD[Channel].Held : 0;
			if( Raw.PAD[Channel].TriggerL>100 ) GSuppressedPAD[Channel] |= PAD_TRIGGER_L;
			if( Raw.PAD[Channel].TriggerR>100 ) GSuppressedPAD[Channel] |= PAD_TRIGGER_R;
		}
		GSuppressedDRC = Raw.DRC.Connected ? Raw.DRC.Held : 0;
		GMenuRepeat[0] = GMenuRepeat[1] = GMenuRepeat[2] = GMenuRepeat[3] = 0.f;
		GLastIRValid = 0;
		GInputOwner = Viewport;
		GInputMode = Mode;
	}

	DOUBLE Now = appSeconds();
	UBOOL DropUSBMotion = GLastInputTime>0.0 && Now-GLastInputTime>0.25;
#ifdef UT99WII_INPUT_TEST
	FLOAT DeltaTime = 1.f/60.f;
#else
	FLOAT DeltaTime = GLastInputTime>0.0 ? (FLOAT)(Now-GLastInputTime) : 0.f;
	DeltaTime = WiiClamp( DeltaTime, 0.f, 0.1f );
#endif
	GLastInputTime = Now;
	GUSBMouseSentX = GUSBMouseSentY = 0;
	WiiUSBInputProcessEvents( Engine, Viewport, Now, DropUSBMotion );

	if( Mode==WII_MODE_MENU && !ModeChanged )
	{
		FWiiRawPads Down;
		if( WiiInputBuildDownRaw(Raw,Down) && WiiInputIsPollingCustomizeWindow() )
		{
			WiiInputRebindDownButtons( Engine, Viewport, Down );
			for( INT Channel=0; Channel<4; ++Channel )
			{
				GSuppressedWiimote[Channel] |= Down.Wiimote[Channel].Held & ~(WPAD_BUTTON_PLUS|WPAD_CLASSIC_BUTTON_PLUS);
				GSuppressedPAD[Channel] |= Down.PAD[Channel].Held & (_WORD)~PAD_BUTTON_START;
				if( Down.PAD[Channel].TriggerL>100 ) GSuppressedPAD[Channel] |= PAD_TRIGGER_L;
				if( Down.PAD[Channel].TriggerR>100 ) GSuppressedPAD[Channel] |= PAD_TRIGGER_R;
			}
			GSuppressedDRC |= Down.DRC.Held & (_WORD)~WIIDRC_BUTTON_PLUS;
		}
	}
	GLastRaw = Raw;

	FWiiRawPads Filtered;
	WiiInputFilterSuppressed( Raw, Filtered );
	FWiiPadFrame Frame;
	WiiInputMerge( Filtered, Frame );
	// libogc smooths up from 0,0 on the first dots, so a pointer counts only once it was on the screen.
	if( !Frame.IRValid || Frame.IROnScreen )
		GIRAcquired = Frame.IRValid;
	else if( !GIRAcquired )
		Frame.IRValid = 0;
	BYTE Desired[IK_MAX];
	WiiInputBuildDesiredKeys( Mode, Frame, Desired );
	WiiInputApplyDesiredKeys( Engine, Viewport, Desired, DeltaTime, Mode );
	WiiUSBInputRepeatUpdate( Engine, Viewport, Mode, DeltaTime );

	FLOAT NX = 0.f, NY = 0.f;
	if( Mode==WII_MODE_GAME )
	{
		FLOAT ScaleXYZ = WiiInputGetSetting( &UWiiInput::ScaleXYZ, 1000.f );
		FLOAT ScaleRUV = WiiInputGetSetting( &UWiiInput::ScaleRUV, 2000.f );
		FLOAT MoveLength = sqrtf( Frame.MoveX*Frame.MoveX + Frame.MoveY*Frame.MoveY );
		GAxisState[0] = WiiLatchMoveAxis( Frame.MoveX, MoveLength, GMoveAxisDir[0] ) * ScaleXYZ * DeltaTime;
		GAxisState[1] = WiiLatchMoveAxis( Frame.MoveY, MoveLength, GMoveAxisDir[1] ) * ScaleXYZ * DeltaTime;
		GAxisState[2] = Frame.LookX * ScaleRUV * DeltaTime;
		GAxisState[3] = Frame.LookY * ScaleRUV * DeltaTime;
		if( GAxisState[0]!=0.f ) WiiInputEvent( Engine, Viewport, IK_JoyX, IST_Axis, GAxisState[0] );
		if( GAxisState[1]!=0.f ) WiiInputEvent( Engine, Viewport, IK_JoyY, IST_Axis, GAxisState[1] );
		if( GAxisState[2]!=0.f ) WiiInputEvent( Engine, Viewport, IK_JoyU, IST_Axis, GAxisState[2] );
		if( GAxisState[3]!=0.f ) WiiInputEvent( Engine, Viewport, IK_JoyV, IST_Axis, GAxisState[3] );

		if( Frame.IRValid )
		{
			FLOAT DX = Frame.IRX-320.f;
			FLOAT DY = Frame.IRY-240.f;
			NX = WiiClamp( DX/320.f, -1.f, 1.f );
			NY = WiiClamp( DY/240.f, -1.f, 1.f );
			FLOAT DeadZone = WiiInputGetSetting( &UWiiInput::IRDeadZone, 40.f );
			FLOAT Sensitivity = WiiInputGetSetting( &UWiiInput::IRSensitivity, 0.15f );
			FLOAT MaxDelta = WiiInputGetSetting( &UWiiInput::IRMaxDelta, 25.f );
			INT MouseX = WiiInputScaleIRMouseDelta( DX, DeadZone, Sensitivity, MaxDelta );
			INT MouseY = WiiInputScaleIRMouseDelta( DY, DeadZone, Sensitivity, MaxDelta );
			// Mouse smoothing keeps an idle axis turning for as long as the other axis moves.
			if( Viewport->Actor && !MouseX && !GUSBMouseSentX && (GUSBMouseLastX<=0.0 || Now-GUSBMouseLastX>0.25) )
				Viewport->Actor->SmoothMouseX = Viewport->Actor->BorrowedMouseX = 0.f;
			if( Viewport->Actor && !MouseY && !GUSBMouseSentY && (GUSBMouseLastY<=0.0 || Now-GUSBMouseLastY>0.25) )
				Viewport->Actor->SmoothMouseY = Viewport->Actor->BorrowedMouseY = 0.f;
			if( MouseX ) WiiInputEvent( Engine, Viewport, IK_MouseX, IST_Axis, MouseX*GIRCountScale );
			if( MouseY ) WiiInputEvent( Engine, Viewport, IK_MouseY, IST_Axis, -MouseY*GIRCountScale );
		}

		GLastIRValid = Frame.IRValid;
		GLastIRX = Frame.IRX;
		GLastIRY = Frame.IRY;
	}
	else if( Mode==WII_MODE_MENU )
	{
		FLOAT MouseScale = WiiInputMouseScale( Viewport->Console );
		FLOAT CursorX, CursorY, GUIScale;
		WiiInputReadMenuCursor( Viewport->Console, CursorX, CursorY, GUIScale );
		// The pointer is absolute, but only a move of the Wiimote re-aims it, so the stick works while it is still.
		if( Frame.IRValid && (!GLastIRValid || fabsf(Frame.IRX-GLastIRX)+fabsf(Frame.IRY-GLastIRY)>2.f) )
		{
			FLOAT PointX, PointY;
			WiiInputPointerToViewport( Viewport, Frame.IRX, Frame.IRY, PointX, PointY );
			FLOAT DX = (PointX/GUIScale - CursorX) / MouseScale;
			FLOAT DY = (CursorY - PointY/GUIScale) / MouseScale;
			if( DX!=0.f ) WiiInputEvent( Engine, Viewport, IK_MouseX, IST_Axis, DX );
			if( DY!=0.f ) WiiInputEvent( Engine, Viewport, IK_MouseY, IST_Axis, DY );
			GLastIRX = Frame.IRX;
			GLastIRY = Frame.IRY;
		}
		GLastIRValid = Frame.IRValid;

		// Quadratic response: slow near the dead zone, full speed at full tilt, direction kept.
		FLOAT StickX = WiiClamp( Frame.MoveX+Frame.LookX, -1.f, 1.f );
		FLOAT StickY = WiiClamp( Frame.MoveY+Frame.LookY, -1.f, 1.f );
		FLOAT Tilt = WiiClamp( sqrtf(StickX*StickX+StickY*StickY), 0.f, 1.f );
		// Top speed is given at 640 wide and scales with the viewport and the GUI scale.
		FLOAT TopSpeed = WiiInputGetSetting( &UWiiInput::MenuStickSpeed, 765.f ) * ((FLOAT)Viewport->SizeX/640.f) / GUIScale;
		FLOAT VelocityX = StickX*Tilt*TopSpeed;
		FLOAT VelocityY = StickY*Tilt*TopSpeed;
		FLOAT StepX = VelocityX*DeltaTime/MouseScale;
		FLOAT StepY = VelocityY*DeltaTime/MouseScale;
		if( StepX!=0.f ) WiiInputEvent( Engine, Viewport, IK_MouseX, IST_Axis, StepX );
		// Stick up is +Y, and UWindow moves the cursor up on a positive delta.
		if( StepY!=0.f ) WiiInputEvent( Engine, Viewport, IK_MouseY, IST_Axis, StepY );
	}
	else
		GLastIRValid = 0;

	APlayerPawn* Actor = Viewport->Actor;
	if( Actor!=GIRActor )
	{
		GIRActor = Actor;
		GIRAppliedYaw = GIRAppliedPitch = 0;
	}
	else if( Actor )
	{
		ULevel* Level = Actor->GetLevel();
		if( Level && Level->GetLevelInfo() && Level->GetLevelInfo()->Pauser==TEXT("") )
		{
			FLOAT YawRange = WiiInputGetSetting( &UWiiInput::IRYawRange, 50.f );
			FLOAT PitchRange = WiiInputGetSetting( &UWiiInput::IRPitchRange, 30.f );
			INT Yaw, Pitch;
			WiiInputApplyIRRotation( Actor->ViewRotation.Yaw, Actor->ViewRotation.Pitch, NX, NY, YawRange, PitchRange, Actor->bInvertMouse!=0, GIRAppliedYaw, GIRAppliedPitch, Yaw, Pitch );
			Actor->ViewRotation.Yaw = Yaw;
			Actor->ViewRotation.Pitch = Pitch;
		}
	}

	GInputUpdating = 0;
	unguard;
}
