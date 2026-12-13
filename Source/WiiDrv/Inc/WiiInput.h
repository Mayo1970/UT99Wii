#ifndef _INC_WIIINPUT
#define _INC_WIIINPUT

#include "Engine.h"

enum EWiiExpansion
{
	WII_EXP_NONE = 0,
	WII_EXP_NUNCHUK = 1,
	WII_EXP_CLASSIC = 2
};

enum EWiiGameButton
{
	WII_GAME_FIRE = 1 << 0,
	WII_GAME_ALTFIRE = 1 << 1,
	WII_GAME_JUMP = 1 << 2,
	WII_GAME_CROUCH = 1 << 3,
	WII_GAME_NEXTWEAPON = 1 << 4,
	WII_GAME_PREVWEAPON = 1 << 5,
	WII_GAME_SCORES = 1 << 6,
	WII_GAME_TALK = 1 << 7,
	WII_GAME_MENU = 1 << 8,
	WII_GAME_EXTRA1 = 1 << 9,
	WII_GAME_EXTRA2 = 1 << 10,
	WII_GAME_EXTRA3 = 1 << 11,
	WII_GAME_EXTRA4 = 1 << 12,
	WII_GAME_EXTRA5 = 1 << 13,
	WII_GAME_EXTRA6 = 1 << 14
};

enum EWiiMenuButton
{
	WII_MENU_CLICK = 1 << 0,
	WII_MENU_BACK = 1 << 1,
	WII_MENU_ENTER = 1 << 2,
	WII_MENU_RIGHTCLICK = 1 << 3,
	WII_MENU_UP = 1 << 4,
	WII_MENU_DOWN = 1 << 5,
	WII_MENU_LEFT = 1 << 6,
	WII_MENU_RIGHT = 1 << 7
};

struct FWiiRawWiimote
{
	UBOOL Connected;
	DWORD Held;
	INT Expansion;
	FLOAT NunchukMag;
	FLOAT NunchukAng;
	FLOAT ClassicLeftMag;
	FLOAT ClassicLeftAng;
	FLOAT ClassicRightMag;
	FLOAT ClassicRightAng;
	UBOOL IRValid;
	UBOOL IRSmoothValid;
	FLOAT IRX;
	FLOAT IRY;
	FLOAT IRSX;
	FLOAT IRSY;
	INT IRAspect;
	INT IROffsetX;
	INT IROffsetY;
};

struct FWiiRawPAD
{
	UBOOL Connected;
	_WORD Held;
	INT StickX;
	INT StickY;
	INT SubStickX;
	INT SubStickY;
	INT TriggerL;
	INT TriggerR;
};

// Wii U GamePad (libwiidrc); only in a Wii U VC inject with a patched fw.img.
struct FWiiRawDRC
{
	UBOOL Connected;
	_WORD Held;
	INT StickX;
	INT StickY;
	INT SubStickX;
	INT SubStickY;
};

struct FWiiRawPads
{
	FWiiRawWiimote Wiimote[4];
	FWiiRawPAD PAD[4];
	FWiiRawDRC DRC;
};

struct FWiiPadFrame
{
	DWORD GameButtons;
	DWORD MenuButtons;
	FLOAT MoveX;
	FLOAT MoveY;
	FLOAT LookX;
	FLOAT LookY;
	UBOOL IRValid;
	UBOOL IROnScreen;
	FLOAT IRX;
	FLOAT IRY;
};

class UWiiInput : public UObject
{
	DECLARE_CLASS(UWiiInput,UObject,CLASS_Transient|CLASS_Config)

public:
	static const TCHAR* StaticConfigName() { return TEXT("User"); }
	void StaticConstructor();

	FLOAT IRDeadZone;
	FLOAT IRSensitivity;
	FLOAT IRMaxDelta;
	FLOAT IRYawRange;
	FLOAT IRPitchRange;
	FLOAT ScaleXYZ;
	FLOAT ScaleRUV;
	FLOAT MenuStickSpeed;
	FLOAT MenuCursorScale;
};

class UWiiViewport;

void WiiInputReadHardware( FWiiRawPads& Raw );
void WiiInputMerge( const FWiiRawPads& Raw, FWiiPadFrame& Frame );
INT WiiInputScaleIRMouseDelta( FLOAT Delta, FLOAT DeadZone, FLOAT Sensitivity, FLOAT MaxDelta );
void WiiInputApplyIRRotation( INT BaseYaw, INT BasePitch, FLOAT NX, FLOAT NY, FLOAT YawRange, FLOAT PitchRange, UBOOL Invert, INT& AppliedYaw, INT& AppliedPitch, INT& OutYaw, INT& OutPitch );
void WiiInputUpdate( UEngine* Engine, UWiiViewport* Viewport, UBOOL Reset );
void WiiInputScaleMenuCursor( UViewport* Viewport, UTexture* Texture, FLOAT OrgX, FLOAT OrgY, FLOAT& X, FLOAT& Y, FLOAT& XL, FLOAT& YL );

#if defined(UT99WII_INPUT_TEST) || defined(UT99WII_NET_TEST)
void WiiInputSetTestOverride( FWiiRawPads* Raw );
void WiiInputTestClearEvents();
UBOOL WiiInputTestWasSent( INT Key, EInputAction Action );
FLOAT WiiInputTestLastDelta( INT Key, EInputAction Action );
INT WiiInputTestEventCount( INT Key, EInputAction Action );
#endif

#endif
