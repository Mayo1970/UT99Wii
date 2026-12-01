#include "WiiUSBInput.h"

#include <gctypes.h>
#include <wiikeyboard/keyboard.h>
#include <ogc/lwp.h>
#include <ogc/mutex.h>
#include <ogc/usbmouse.h>
#include <limits.h>
#include <stdio.h>
#include <unistd.h>

static const INT GWiiUSBQueueSize = 256;
static const INT GWiiUSBThreadStackSize = 8 * 1024;
static FWiiUSBEvent GWiiUSBQueue[GWiiUSBQueueSize];
static INT GWiiUSBRead = 0;
static INT GWiiUSBWrite = 0;
static INT GWiiUSBCount = 0;
static UBOOL GWiiUSBOverflow = 0;
static UBOOL GWiiUSBInitialized = 0;
static UBOOL GWiiUSBKeyboardReady = 0;
static UBOOL GWiiUSBMouseReady = 0;
static UBOOL GWiiUSBThreadReady = 0;
static UBOOL GWiiUSBMutexReady = 0;
static mutex_t GWiiUSBQueueMutex;
static lwp_t GWiiUSBThread;
static u8 GWiiUSBThreadStack[GWiiUSBThreadStackSize] __attribute__((aligned(32)));
#ifdef UT99WII_INPUT_TEST
static UBOOL GWiiUSBTestOverride = 0;
#endif

static INT WiiUSBInputSaturateAdd( INT A, INT B )
{
	if( B>0 && A>INT_MAX-B )
		return INT_MAX;
	if( B<0 && A<INT_MIN-B )
		return INT_MIN;
	return A+B;
}

static void WiiUSBInputQueueEvent( const FWiiUSBEvent& Event, UBOOL FromTest )
{
	if( !GWiiUSBMutexReady )
		return;
	LWP_MutexLock( GWiiUSBQueueMutex );
#ifdef UT99WII_INPUT_TEST
	if( GWiiUSBTestOverride && !FromTest )
	{
		LWP_MutexUnlock( GWiiUSBQueueMutex );
		return;
	}
#endif
	if( GWiiUSBCount )
	{
		INT LastIndex = (GWiiUSBWrite+GWiiUSBQueueSize-1)%GWiiUSBQueueSize;
		FWiiUSBEvent& Last = GWiiUSBQueue[LastIndex];
		if( Event.Type==MOUSE && Last.Type==MOUSE && Event.Buttons==Last.Buttons && Event.DZ==0 && Last.DZ==0 )
		{
			Last.DX = WiiUSBInputSaturateAdd( Last.DX, Event.DX );
			Last.DY = WiiUSBInputSaturateAdd( Last.DY, Event.DY );
			LWP_MutexUnlock( GWiiUSBQueueMutex );
			return;
		}
	}
	if( GWiiUSBCount==GWiiUSBQueueSize )
		GWiiUSBOverflow = 1;
	else
	{
		GWiiUSBQueue[GWiiUSBWrite] = Event;
		GWiiUSBWrite = (GWiiUSBWrite+1)%GWiiUSBQueueSize;
		++GWiiUSBCount;
	}
	LWP_MutexUnlock( GWiiUSBQueueMutex );
}

static void* WiiUSBInputDrainThread( void* Unused )
{
	(void)Unused;
	for(;;)
	{
		for(;;)
		{
			UBOOL ReadEvent = 0;
			if( GWiiUSBKeyboardReady )
			{
				keyboard_event KeyboardEvent;
				if( KEYBOARD_GetEvent(&KeyboardEvent) )
				{
					FWiiUSBEvent Event;
					Event.Type = 0;
					Event.KeyCode = 0;
					Event.Symbol = 0;
					Event.Modifiers = 0;
					Event.Buttons = 0;
					Event.DX = Event.DY = Event.DZ = 0;
					if( KeyboardEvent.type==KEYBOARD_PRESSED )
					{
						Event.Type = KEY_PRESS;
						Event.KeyCode = KeyboardEvent.keycode;
						Event.Symbol = KeyboardEvent.symbol;
						Event.Modifiers = KeyboardEvent.modifiers;
					}
					else if( KeyboardEvent.type==KEYBOARD_RELEASED )
					{
						Event.Type = KEY_RELEASE;
						Event.KeyCode = KeyboardEvent.keycode;
						Event.Modifiers = KeyboardEvent.modifiers;
					}
					else if( KeyboardEvent.type==KEYBOARD_DISCONNECTED )
						Event.Type = KEYBOARD_GONE;
					if( Event.Type )
						WiiUSBInputQueueEvent( Event, 0 );
					ReadEvent = 1;
				}
			}
			if( GWiiUSBMouseReady )
			{
				mouse_event MouseEvent;
				if( MOUSE_GetEvent(&MouseEvent) )
				{
					FWiiUSBEvent Event;
					Event.Type = MOUSE;
					Event.KeyCode = 0;
					Event.Symbol = 0;
					Event.Modifiers = 0;
					Event.Buttons = MouseEvent.button;
					Event.DX = MouseEvent.rx;
					Event.DY = MouseEvent.ry;
					Event.DZ = MouseEvent.rz;
					WiiUSBInputQueueEvent( Event, 0 );
					ReadEvent = 1;
				}
			}
			if( !ReadEvent )
				break;
		}
		usleep( 4000 );
	}
	return NULL;
}

void WiiUSBInputInit()
{
	if( GWiiUSBInitialized )
		return;
	GWiiUSBInitialized = 1;
	if( LWP_MutexInit(&GWiiUSBQueueMutex, false ) )
	{
		printf( "UT99Wii: USB input queue mutex init failed\n" );
		return;
	}
	GWiiUSBMutexReady = 1;

	INT KeyboardResult = KEYBOARD_Init( NULL );
	GWiiUSBKeyboardReady = KeyboardResult==0;
	if( !GWiiUSBKeyboardReady )
		printf( "UT99Wii: USB keyboard init failed (%d)\n", KeyboardResult );

	INT MouseResult = MOUSE_Init();
	GWiiUSBMouseReady = MouseResult==0;
	if( !GWiiUSBMouseReady )
		printf( "UT99Wii: USB mouse init failed (%d)\n", MouseResult );

	// Above the main thread: it must empty the malloc'ed libogc queues during level loads.
	INT ThreadResult = LWP_CreateThread( &GWiiUSBThread, WiiUSBInputDrainThread, NULL, GWiiUSBThreadStack, sizeof(GWiiUSBThreadStack), 70 );
	GWiiUSBThreadReady = ThreadResult==0;
	if( !GWiiUSBThreadReady )
		printf( "UT99Wii: USB input drain thread create failed (%d)\n", ThreadResult );
}

UBOOL WiiUSBInputGetEvent( FWiiUSBEvent& Event )
{
	UBOOL Result = 0;
	if( !GWiiUSBMutexReady )
		return 0;
	LWP_MutexLock( GWiiUSBQueueMutex );
	if( GWiiUSBCount )
	{
		Event = GWiiUSBQueue[GWiiUSBRead];
		GWiiUSBRead = (GWiiUSBRead+1)%GWiiUSBQueueSize;
		--GWiiUSBCount;
		Result = 1;
	}
	LWP_MutexUnlock( GWiiUSBQueueMutex );
	return Result;
}

UBOOL WiiUSBInputTakeOverflow()
{
	if( !GWiiUSBMutexReady )
		return 0;
	LWP_MutexLock( GWiiUSBQueueMutex );
	UBOOL Result = GWiiUSBOverflow;
	GWiiUSBOverflow = 0;
	LWP_MutexUnlock( GWiiUSBQueueMutex );
	return Result;
}

UBOOL WiiUSBInputMouseConnected()
{
#ifdef UT99WII_INPUT_TEST
	if( GWiiUSBTestOverride )
		return 1;
#endif
	return GWiiUSBMouseReady && MOUSE_IsConnected();
}

INT WiiUSBKeyToInput( BYTE KeyCode, _WORD Modifiers )
{
	if( KeyCode>=4 && KeyCode<=29 )
		return IK_A + (KeyCode-4);
	if( KeyCode>=30 && KeyCode<=38 )
		return IK_1 + (KeyCode-30);
	if( KeyCode==39 )
		return IK_0;
	if( KeyCode>=59 && KeyCode<=69 )
		return IK_F1 + (KeyCode-59);
	if( KeyCode>=104 && KeyCode<=115 )
		return IK_F13 + (KeyCode-104);
	if( KeyCode>=89 && KeyCode<=99 )
	{
		if( (Modifiers&MOD_NUMLOCK) && !(Modifiers&MOD_ANYSHIFT) )
		{
			if( KeyCode<=97 )
				return IK_NumPad1 + (KeyCode-89);
			if( KeyCode==98 )
				return IK_NumPad0;
			return IK_NumPadPeriod;
		}
		switch( KeyCode )
		{
			case 89: return IK_End;
			case 90: return IK_Down;
			case 91: return IK_PageDown;
			case 92: return IK_Left;
			case 93: return 0;
			case 94: return IK_Right;
			case 95: return IK_Home;
			case 96: return IK_Up;
			case 97: return IK_PageUp;
			case 98: return IK_Insert;
			case 99: return IK_Delete;
		}
	}
	switch( KeyCode )
	{
		case 40: return IK_Enter;
		case 41: return IK_Escape;
		case 42: return IK_Backspace;
		case 43: return IK_Tab;
		case 44: return IK_Space;
		case 45: return IK_Minus;
		case 46: return IK_Equals;
		case 47: return IK_LeftBracket;
		case 48: return IK_RightBracket;
		case 49: case 50: case 100: return IK_Backslash;
		case 51: return IK_Semicolon;
		case 52: return IK_SingleQuote;
		case 53: return IK_Tilde;
		case 54: return IK_Comma;
		case 55: return IK_Period;
		case 56: return IK_Slash;
		case 57: return IK_CapsLock;
		case 70: return IK_PrintScrn;
		case 71: return IK_ScrollLock;
		case 72: return IK_Pause;
		case 73: return IK_Insert;
		case 74: return IK_Home;
		case 75: return IK_PageUp;
		case 76: return IK_Delete;
		case 77: return IK_End;
		case 78: return IK_PageDown;
		case 79: return IK_Right;
		case 80: return IK_Left;
		case 81: return IK_Down;
		case 82: return IK_Up;
		case 83: return IK_NumLock;
		case 84: return IK_GreySlash;
		case 85: return IK_GreyStar;
		case 86: return IK_GreyMinus;
		case 87: return IK_GreyPlus;
		case 88: return IK_Enter;
		case 224: case 228: return IK_Ctrl;
		case 225: case 229: return IK_Shift;
		case 226: case 230: return IK_Alt;
	}
	return 0;
}

INT WiiUSBKeyToChar( _WORD Symbol, _WORD Modifiers )
{
	if( (Modifiers&(MOD_ANYCONTROL|MOD_ANYMETA)) && !(Modifiers&MOD_MODESHIFT) )
		return 0;
	if( (Symbol>=0x20 && Symbol<=0x7e) || (Symbol>=0xa0 && Symbol<=0xff) )
		return Symbol;
	if( (Symbol>=0xf22a && Symbol<=0xf239) || Symbol==0xf23d || Symbol==0xf220 )
		return Symbol&0x7f;
	return 0;
}

#ifdef UT99WII_INPUT_TEST
void WiiUSBInputTestPush( const FWiiUSBEvent& Event )
{
	WiiUSBInputQueueEvent( Event, 1 );
}

void WiiUSBInputTestSetOverride( UBOOL Value )
{
	if( !GWiiUSBMutexReady )
		return;
	LWP_MutexLock( GWiiUSBQueueMutex );
	GWiiUSBTestOverride = Value;
	GWiiUSBRead = GWiiUSBWrite = GWiiUSBCount = 0;
	GWiiUSBOverflow = 0;
	LWP_MutexUnlock( GWiiUSBQueueMutex );
}
#endif
