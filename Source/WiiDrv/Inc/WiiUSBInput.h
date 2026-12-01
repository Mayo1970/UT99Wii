#ifndef _INC_WIIUSBINPUT
#define _INC_WIIUSBINPUT

#include "Engine.h"

enum EWiiUSBEventType
{
	KEY_PRESS = 1,
	KEY_RELEASE,
	KEYBOARD_GONE,
	MOUSE
};

struct FWiiUSBEvent
{
	BYTE Type;
	BYTE KeyCode;
	_WORD Symbol;
	_WORD Modifiers;
	BYTE Buttons;
	INT DX;
	INT DY;
	INT DZ;
};

void WiiUSBInputInit();
UBOOL WiiUSBInputGetEvent( FWiiUSBEvent& Event );
UBOOL WiiUSBInputTakeOverflow();
UBOOL WiiUSBInputMouseConnected();
INT WiiUSBKeyToInput( BYTE KeyCode, _WORD Modifiers );
INT WiiUSBKeyToChar( _WORD Symbol, _WORD Modifiers );

#ifdef UT99WII_INPUT_TEST
void WiiUSBInputTestPush( const FWiiUSBEvent& Event );
void WiiUSBInputTestSetOverride( UBOOL Value );
#endif

#endif
