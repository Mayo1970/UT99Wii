#include "Engine.h"
#include "UnCon.h"
#include "FMallocWii.h"
#include "GXDrv.h"

#include <gccore.h>
#include <stdio.h>

enum EWiiRenderSmokePhase
{
	WRS_Intro,
	WRS_MenuWait,
	WRS_MenuHover,
	WRS_MenuClickWait,
	WRS_MenuCloseFirst,
	WRS_MenuCloseSecond,
	WRS_EntryWait,
	WRS_DMWait,
	WRS_DMGame,
	WRS_DMScoresCapture,
	WRS_DMBotPrepare,
	WRS_DMBotCapture,
	WRS_TourWait,
	WRS_TourBotPrepare,
	WRS_TourBotCapture,
	WRS_Done
};

enum EWiiRenderSmokeScene
{
	WRSS_Intro,
	WRSS_Menu,
	WRSS_MenuPulldown,
	WRSS_Entry,
	WRSS_Deck16,
	WRSS_Morpheus,
	WRSS_Gothic,
	WRSS_Face,
	WRSS_Pressure,
	WRSS_Sesmar,
	WRSS_Count
};

struct FWiiRenderSmokeCounts
{
	INT Complex;
	INT Gouraud;
	INT Tile;
};

static const char* GSceneNames[WRSS_Count] =
{
	"intro",
	"menu",
	"menu-bar",
	"entry",
	"dm-deck16",
	"DM-Morpheus",
	"DM-Gothic",
	"CTF-Face",
	"DM-Pressure",
	"DOM-Sesmar"
};

static const TCHAR* GTourMaps[5] =
{
	TEXT("DM-Morpheus"),
	TEXT("DM-Gothic"),
	TEXT("CTF-Face"),
	TEXT("DM-Pressure"),
	TEXT("DOM-Sesmar")
};

static EWiiRenderSmokePhase GPhase = WRS_Intro;
static FWiiRenderSmokeCounts GSceneCounts[WRSS_Count];
static const TCHAR* GFailure = NULL;
static UClass* GBotClass = NULL;
static FName GDeckBotNames[4];
static FName GTourBotName = NAME_None;
static INT GLastComplex = 0;
static INT GLastGouraud = 0;
static INT GLastTile = 0;
static INT GLevelWaitTicks = 0;
static INT GIntroFrames = 0;
static INT GPhaseTicks = 0;
static INT GEntryFrames = 0;
static INT GDMFrames = 0;
static INT GDMShots = 0;
static INT GDeckBotCount = 0;
static INT GBotIndex = 0;
static INT GBotWaitTicks = 0;
static INT GTourIndex = 0;
static INT GTourFrames = 0;
static INT GTourWaitTicks = 0;
static UBOOL GDeckBotNamesSet = 0;
static UBOOL GInitialized = 0;
static UBOOL GFinished = 0;

static void WiiRenderSmokeSetFailure( const TCHAR* Reason )
{
	if( !GFailure )
		GFailure = Reason;
}

static INT WiiRenderSmokeSceneForPhase()
{
	switch( GPhase )
	{
	case WRS_Intro:
		return WRSS_Intro;
	case WRS_MenuWait:
	case WRS_MenuHover:
		return WRSS_Menu;
	case WRS_MenuClickWait:
	case WRS_MenuCloseFirst:
	case WRS_MenuCloseSecond:
		return WRSS_MenuPulldown;
	case WRS_EntryWait:
		return WRSS_Entry;
	case WRS_DMWait:
	case WRS_DMGame:
	case WRS_DMScoresCapture:
	case WRS_DMBotPrepare:
	case WRS_DMBotCapture:
		return WRSS_Deck16;
	case WRS_TourWait:
	case WRS_TourBotPrepare:
	case WRS_TourBotCapture:
		return WRSS_Morpheus + GTourIndex;
	default:
		return INDEX_NONE;
	}
}

static void WiiRenderSmokeAccumulateDrawCalls( UGXRenderDevice* Device, INT Scene )
{
	INT Complex = 0, Gouraud = 0, Tile = 0;
	Device->GetDrawCallCounts( Complex, Gouraud, Tile );
	INT ComplexDelta = Complex>=GLastComplex ? Complex-GLastComplex : Complex;
	INT GouraudDelta = Gouraud>=GLastGouraud ? Gouraud-GLastGouraud : Gouraud;
	INT TileDelta = Tile>=GLastTile ? Tile-GLastTile : Tile;
	GLastComplex = Complex;
	GLastGouraud = Gouraud;
	GLastTile = Tile;
	if( Scene>=0 && Scene<WRSS_Count )
	{
		GSceneCounts[Scene].Complex += ComplexDelta;
		GSceneCounts[Scene].Gouraud += GouraudDelta;
		GSceneCounts[Scene].Tile += TileDelta;
	}
}

static void WiiRenderSmokeShot( UViewport* Viewport, const char* Name )
{
	// A Dolphin dump is one present late, so the same frame is drawn again.
	for( INT i=0; i<3; ++i )
		Viewport->Repaint( 1 );
	printf( "UTW_SHOT %s\n", Name );
	fflush( stdout );
	for( INT i=0; i<180; ++i )
		VIDEO_WaitVSync();
}

static UBOOL WiiRenderSmokeKey( UEngine* Engine, EInputKey Key, EInputAction Action )
{
	if( !Engine || !Engine->Client || !Engine->Client->Viewports.Num() )
		return 0;
	UViewport* Viewport = Engine->Client->Viewports(0);
	return Engine->InputEvent( Viewport, Key, Action, 0.f );
}

static void WiiRenderSmokeEscape( UEngine* Engine )
{
	WiiRenderSmokeKey( Engine, IK_Escape, IST_Press );
	WiiRenderSmokeKey( Engine, IK_Escape, IST_Release );
}

static UBOOL WiiRenderSmokeMenuActive( UViewport* Viewport, UBOOL& Found )
{
	Found = 0;
	if( !Viewport || !Viewport->Console )
		return 0;
	UProperty* Property = FindField<UProperty>( Viewport->Console->GetClass(), TEXT("bUWindowActive") );
	UBoolProperty* BoolProperty = Cast<UBoolProperty>( Property );
	if( !BoolProperty )
		return 0;
	Found = 1;
	DWORD Value = *(DWORD*)((BYTE*)Viewport->Console + Property->Offset);
	return (Value & BoolProperty->BitMask) != 0;
}

static UBOOL WiiRenderSmokeBrowse( UGameEngine* Game, const TCHAR* URL )
{
	if( !Game )
	{
		WiiRenderSmokeSetFailure( TEXT("game engine unavailable for map change") );
		return 0;
	}
	FString Error;
	FURL ParsedURL( &Game->LastURL, URL, TRAVEL_Absolute );
	if( !ParsedURL.Valid || !Game->Browse( ParsedURL, NULL, Error ) )
	{
		WiiRenderSmokeSetFailure( TEXT("map browse request failed") );
		return 0;
	}
	return 1;
}

static UBOOL WiiRenderSmokeIsMap( ULevel* Level, const TCHAR* Name )
{
	return Level && Level->GetOuter() && appStricmp( Level->GetOuter()->GetName(), Name )==0;
}

static UClass* WiiRenderSmokeGetBotClass()
{
	if( !GBotClass )
		GBotClass = UObject::StaticLoadClass( APawn::StaticClass(), NULL, TEXT("Botpack.Bot"), NULL, LOAD_NoWarn, NULL );
	return GBotClass;
}

static INT WiiRenderSmokeCollectBots( ULevel* Level, UClass* BotClass, FName* Names, INT MaxNames )
{
	if( !Level || !BotClass )
		return 0;
	INT Count = 0;
	for( INT i=0; i<Level->Actors.Num() && Count<MaxNames; ++i )
	{
		APawn* Pawn = Cast<APawn>( Level->Actors(i) );
		if( !Pawn || Pawn->bDeleteMe || Pawn->Health<=0 || !Pawn->IsA(BotClass) )
			continue;
		UBOOL Duplicate = 0;
		for( INT j=0; j<Count; ++j )
			if( Names[j]==Pawn->GetFName() )
				Duplicate = 1;
		if( !Duplicate )
			Names[Count++] = Pawn->GetFName();
	}
	return Count;
}

static APawn* WiiRenderSmokeFindBot( ULevel* Level, UClass* BotClass, FName Name )
{
	if( !Level || !BotClass || Name==NAME_None )
		return NULL;
	for( INT i=0; i<Level->Actors.Num(); ++i )
	{
		APawn* Pawn = Cast<APawn>( Level->Actors(i) );
		if( Pawn && !Pawn->bDeleteMe && Pawn->Health>0 && Pawn->IsA(BotClass) && Pawn->GetFName()==Name )
			return Pawn;
	}
	return NULL;
}

static INT WiiRenderSmokeCountBots( ULevel* Level, UClass* BotClass )
{
	if( !Level || !BotClass )
		return 0;
	INT Count = 0;
	for( INT i=0; i<Level->Actors.Num(); ++i )
	{
		APawn* Pawn = Cast<APawn>( Level->Actors(i) );
		if( Pawn && !Pawn->bDeleteMe && Pawn->Health>0 && Pawn->IsA(BotClass) )
			++Count;
	}
	return Count;
}

static void WiiRenderSmokeKeepPlayerAlive( APlayerPawn* Player )
{
	if( Player )
	{
		Player->bReadyToPlay = 1;
		Player->ReducedDamageType = FName(TEXT("All"));
		Player->Health = 100;
	}
}

static UBOOL WiiRenderSmokeSetBotView( APlayerPawn* Player, ULevel* Level, INT Index, UBOOL BehindView )
{
	APawn* Bot = WiiRenderSmokeFindBot( Level, WiiRenderSmokeGetBotClass(), GDeckBotNames[Index] );
	if( !Bot )
		return 0;
	Player->ViewTarget = Bot;
	Player->bBehindView = BehindView;
	return 1;
}

static UBOOL WiiRenderSmokeSetTourBotView( APlayerPawn* Player, ULevel* Level )
{
	FName Name = NAME_None;
	if( WiiRenderSmokeCollectBots( Level, WiiRenderSmokeGetBotClass(), &Name, 1 )<1 )
		return 0;
	APawn* Bot = WiiRenderSmokeFindBot( Level, WiiRenderSmokeGetBotClass(), Name );
	if( !Bot )
		return 0;
	GTourBotName = Name;
	Player->ViewTarget = Bot;
	Player->bBehindView = 1;
	return 1;
}

static void WiiRenderSmokeFinish( UEngine* Engine )
{
	if( GFinished )
		return;
	GFinished = 1;
	if( GIsCriticalError )
		WiiRenderSmokeSetFailure( TEXT("critical engine error") );
	if( GDeckBotCount<4 )
		WiiRenderSmokeSetFailure( TEXT("fewer than four living bots in DM-Deck16][") );

	UBOOL HeapOk = 0;
	try
	{
		appWiiMalloc().HeapCheck();
		HeapOk = 1;
	}
	catch( ... )
	{
		HeapOk = 0;
	}
	if( !HeapOk )
		WiiRenderSmokeSetFailure( TEXT("heap check failed") );

	for( INT i=0; i<WRSS_Count; ++i )
	{
		printf( "UTW_RENDER scene %s complex=%d gouraud=%d tile=%d\n", GSceneNames[i],
			GSceneCounts[i].Complex, GSceneCounts[i].Gouraud, GSceneCounts[i].Tile );
		if( GSceneCounts[i].Complex==0 && GSceneCounts[i].Gouraud==0 && GSceneCounts[i].Tile==0 )
			WiiRenderSmokeSetFailure( TEXT("zero draw calls in a scene") );
		if( (i==WRSS_Deck16 || i==WRSS_Morpheus || i==WRSS_Gothic || i==WRSS_Pressure)
		&& GSceneCounts[i].Gouraud==0 )
			WiiRenderSmokeSetFailure( TEXT("zero gouraud calls in a DM scene") );
	}

	UGXRenderDevice* Device = NULL;
	if( Engine && Engine->Client && Engine->Client->Viewports.Num() )
		Device = Cast<UGXRenderDevice>( Engine->Client->Viewports(0)->RenDev );
	if( Device )
	{
		TCHAR TextureLine[256];
		Device->GetTextureCacheStatsLine( TextureLine );
		printf( "UTW_RENDER texture %s\n", appToAnsi(TextureLine) );
	}
	else
		printf( "UTW_RENDER texture unavailable\n" );

	if( GFailure )
		printf( "UTW_RENDER FAIL: %s\n", appToAnsi(GFailure) );
	else
		printf( "UTW_RENDER PASS\n" );
	fflush( stdout );
}

static void WiiRenderSmokeStartEntry( UGameEngine* Game )
{
	GLevelWaitTicks = 0;
	GEntryFrames = 0;
	if( WiiRenderSmokeBrowse( Game, TEXT("Entry") ) )
		GPhase = WRS_EntryWait;
	else
		GPhase = WRS_Done;
}

static void WiiRenderSmokeStartDeck16( UGameEngine* Game )
{
	GLevelWaitTicks = 0;
	GDMFrames = 0;
	GDMShots = 0;
	GDeckBotCount = 0;
	GDeckBotNamesSet = 0;
	for( INT i=0; i<4; ++i )
		GDeckBotNames[i] = NAME_None;
	if( WiiRenderSmokeBrowse( Game,
		TEXT("DM-Deck16][?Game=Botpack.DeathMatchPlus?TimeLimit=0?FragLimit=0") ) )
		GPhase = WRS_DMWait;
	else
		GPhase = WRS_Done;
}

static void WiiRenderSmokeStartTourMap( UGameEngine* Game )
{
	if( GTourIndex>=5 )
	{
		GPhase = WRS_Done;
		return;
	}
	GLevelWaitTicks = 0;
	GTourFrames = 0;
	GTourWaitTicks = 0;
	GTourBotName = NAME_None;
	FString URL = FString::Printf( TEXT("%s?Game=Botpack.DeathMatchPlus?TimeLimit=0?FragLimit=0"), GTourMaps[GTourIndex] );
	if( WiiRenderSmokeBrowse( Game, *URL ) )
		GPhase = WRS_TourWait;
	else
		GPhase = WRS_Done;
}

static UBOOL WiiRenderSmokeLevelWaitExpired()
{
	return ++GLevelWaitTicks > 1200;
}

UBOOL WiiRenderSmokeTick( UEngine* Engine )
{
	guard(WiiRenderSmokeTick);
	if( GFinished )
		return 1;
	if( !GInitialized )
	{
		GInitialized = 1;
		GPhase = WRS_Intro;
	}
	UGameEngine* Game = Cast<UGameEngine>( Engine );
	UViewport* Viewport = Engine && Engine->Client && Engine->Client->Viewports.Num()
		? Engine->Client->Viewports(0) : NULL;
	APlayerPawn* Player = Viewport ? Viewport->Actor : NULL;
	ULevel* Level = Game ? Game->GLevel : NULL;
	UGXRenderDevice* Device = Viewport ? Cast<UGXRenderDevice>( Viewport->RenDev ) : NULL;
	if( !Device )
	{
		WiiRenderSmokeSetFailure( TEXT("RenDev is not UGXRenderDevice") );
		GPhase = WRS_Done;
	}
	else
		WiiRenderSmokeAccumulateDrawCalls( Device, WiiRenderSmokeSceneForPhase() );

	if( GIsCriticalError )
	{
		WiiRenderSmokeSetFailure( TEXT("critical engine error") );
		GPhase = WRS_Done;
	}

	const TCHAR* MapName = Level && Level->GetOuter() ? Level->GetOuter()->GetName() : TEXT("None");
	switch( GPhase )
	{
	case WRS_Intro:
		if( appStricmp( MapName, TEXT("CityIntro") )!=0 )
		{
			if( WiiRenderSmokeLevelWaitExpired() )
			{
				WiiRenderSmokeSetFailure( TEXT("CityIntro did not load within 1200 ticks") );
				GPhase = WRS_Done;
			}
			break;
		}
		GLevelWaitTicks = 0;
		if( ++GIntroFrames==150 )
			WiiRenderSmokeShot( Viewport, "intro-150" );
		if( GIntroFrames==300 )
		{
			WiiRenderSmokeShot( Viewport, "intro-300" );
			WiiRenderSmokeEscape( Engine );
			GPhaseTicks = 0;
			GPhase = WRS_MenuWait;
		}
		break;

	case WRS_MenuWait:
		if( ++GPhaseTicks>=60 )
		{
			UBOOL Found = 0;
			UBOOL Active = WiiRenderSmokeMenuActive( Viewport, Found );
			if( !Found )
				WiiRenderSmokeSetFailure( TEXT("bUWindowActive field unavailable") );
			else if( !Active )
				WiiRenderSmokeSetFailure( TEXT("menu not active after Escape") );
			WiiRenderSmokeShot( Viewport, "menu" );
			if( Viewport )
			{
				Engine->InputEvent( Viewport, IK_MouseX, IST_Axis, -1000.f );
				Engine->InputEvent( Viewport, IK_MouseY, IST_Axis, 1000.f );
			}
			GPhaseTicks = 0;
			GPhase = WRS_MenuHover;
		}
		break;

	case WRS_MenuHover:
		if( ++GPhaseTicks>=1 )
		{
			WiiRenderSmokeKey( Engine, IK_LeftMouse, IST_Press );
			WiiRenderSmokeKey( Engine, IK_LeftMouse, IST_Release );
			GPhaseTicks = 0;
			GPhase = WRS_MenuClickWait;
		}
		break;

	case WRS_MenuClickWait:
		WiiRenderSmokeShot( Viewport, "menu-bar" );
		WiiRenderSmokeEscape( Engine );
		GPhase = WRS_MenuCloseFirst;
		break;

	case WRS_MenuCloseFirst:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiRenderSmokeMenuActive( Viewport, Found );
		if( !Found )
			WiiRenderSmokeSetFailure( TEXT("bUWindowActive field unavailable") );
		if( Active || !Found )
		{
			WiiRenderSmokeEscape( Engine );
			GPhase = WRS_MenuCloseSecond;
		}
		else
			WiiRenderSmokeStartEntry( Game );
		break;
	}

	case WRS_MenuCloseSecond:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiRenderSmokeMenuActive( Viewport, Found );
		if( Found && Active )
			WiiRenderSmokeSetFailure( TEXT("menu remained active after Escape") );
		WiiRenderSmokeStartEntry( Game );
		break;
	}

	case WRS_EntryWait:
		if( WiiRenderSmokeIsMap( Level, TEXT("Entry") ) )
		{
			GLevelWaitTicks = 0;
			if( ++GEntryFrames>=30 )
			{
				WiiRenderSmokeShot( Viewport, "entry" );
				WiiRenderSmokeStartDeck16( Game );
			}
		}
		else if( WiiRenderSmokeLevelWaitExpired() )
		{
			WiiRenderSmokeSetFailure( TEXT("Entry did not load within 1200 ticks") );
			GPhase = WRS_Done;
		}
		break;

	case WRS_DMWait:
		if( WiiRenderSmokeIsMap( Level, TEXT("DM-Deck16][") ) )
		{
			GLevelWaitTicks = 0;
			GDMFrames = 0;
			GPhase = WRS_DMGame;
		}
		else if( WiiRenderSmokeLevelWaitExpired() )
		{
			WiiRenderSmokeSetFailure( TEXT("DM-Deck16][ did not load within 1200 ticks") );
			GPhase = WRS_Done;
		}
		break;

	case WRS_DMGame:
		if( !WiiRenderSmokeIsMap( Level, TEXT("DM-Deck16][") ) )
		{
			WiiRenderSmokeSetFailure( TEXT("DM-Deck16][ changed unexpectedly") );
			GPhase = WRS_Done;
			break;
		}
		WiiRenderSmokeKeepPlayerAlive( Player );
		if( Player )
		{
			Player->ViewTarget = NULL;
			Player->bBehindView = 0;
			Player->bShowScores = 0;
		}
		++GDMFrames;
		GBotClass = WiiRenderSmokeGetBotClass();
		GDeckBotCount = WiiRenderSmokeCountBots( Level, GBotClass );
		if( GDMFrames>=120 && !GDeckBotNamesSet && GDeckBotCount>=4 )
			GDeckBotNamesSet = WiiRenderSmokeCollectBots( Level, GBotClass, GDeckBotNames, 4 )>=4;
		if( !GDeckBotNamesSet && GDMFrames>1200 )
		{
			WiiRenderSmokeSetFailure( TEXT("fewer than four living bots in DM-Deck16][") );
			GPhase = WRS_Done;
			break;
		}
		if( GDeckBotNamesSet && GDMShots==0 && GDMFrames>=120 )
		{
			WiiRenderSmokeShot( Viewport, "dm-hud-1" );
			GDMShots = 1;
		}
		else if( GDMShots==1 && GDMFrames>=240 )
		{
			WiiRenderSmokeShot( Viewport, "dm-hud-2" );
			WiiRenderSmokeKey( Engine, IK_LeftMouse, IST_Press );
			GDMShots = 2;
		}
		else if( GDMShots==2 && GDMFrames>=400 )
		{
			WiiRenderSmokeShot( Viewport, "dm-hud-3" );
			WiiRenderSmokeKey( Engine, IK_LeftMouse, IST_Release );
			if( Player )
				Player->bShowScores = 1;
			GPhase = WRS_DMScoresCapture;
		}
		break;

	case WRS_DMScoresCapture:
		WiiRenderSmokeKeepPlayerAlive( Player );
		if( Player )
			Player->bShowScores = 1;
		WiiRenderSmokeShot( Viewport, "dm-scores" );
		if( Player )
			Player->bShowScores = 0;
		GBotClass = WiiRenderSmokeGetBotClass();
		GBotIndex = 0;
		GBotWaitTicks = 0;
		GPhase = WRS_DMBotPrepare;
		break;

	case WRS_DMBotPrepare:
		WiiRenderSmokeKeepPlayerAlive( Player );
		if( !Player || !WiiRenderSmokeIsMap( Level, TEXT("DM-Deck16][") ) )
		{
			WiiRenderSmokeSetFailure( TEXT("DM player view unavailable") );
			GPhase = WRS_Done;
			break;
		}
		Player->bShowScores = 0;
		if( WiiRenderSmokeSetBotView( Player, Level, GBotIndex, GBotIndex%2==0 ) )
		{
			GBotWaitTicks = 0;
			GPhase = WRS_DMBotCapture;
		}
		else if( ++GBotWaitTicks>1200 )
		{
			WiiRenderSmokeSetFailure( TEXT("DM bot view timed out") );
			GPhase = WRS_Done;
		}
		break;

	case WRS_DMBotCapture:
		WiiRenderSmokeKeepPlayerAlive( Player );
		// A tween keeps the mesh detail of the last draw, so a camera cut needs time.
		if( ++GBotWaitTicks<20 )
			break;
		if( !Player || !WiiRenderSmokeIsMap( Level, TEXT("DM-Deck16][") ) )
		{
			WiiRenderSmokeSetFailure( TEXT("DM bot view unavailable") );
			GPhase = WRS_Done;
			break;
		}
		if( WiiRenderSmokeFindBot( Level, WiiRenderSmokeGetBotClass(), GDeckBotNames[GBotIndex] ) )
		{
			char ShotName[32];
			snprintf( ShotName, sizeof(ShotName), "dm-bot-%d", GBotIndex+1 );
			WiiRenderSmokeShot( Viewport, ShotName );
			if( ++GBotIndex>=4 )
			{
				GTourIndex = 0;
				WiiRenderSmokeStartTourMap( Game );
			}
			else
			{
				GBotWaitTicks = 0;
				GPhase = WRS_DMBotPrepare;
			}
		}
		else
		{
			GPhase = WRS_DMBotPrepare;
			if( ++GBotWaitTicks>1200 )
			{
				WiiRenderSmokeSetFailure( TEXT("DM bot view timed out") );
				GPhase = WRS_Done;
			}
		}
		break;

	case WRS_TourWait:
		WiiRenderSmokeKeepPlayerAlive( Player );
		if( Player )
		{
			Player->ViewTarget = NULL;
			Player->bBehindView = 0;
		}
		if( WiiRenderSmokeIsMap( Level, GTourMaps[GTourIndex] ) )
		{
			GLevelWaitTicks = 0;
			if( ++GTourFrames>=120 )
			{
				char ShotName[64];
				snprintf( ShotName, sizeof(ShotName), "tour-%s-player", appToAnsi(GTourMaps[GTourIndex]) );
				WiiRenderSmokeShot( Viewport, ShotName );
				GTourWaitTicks = 0;
				GPhase = WRS_TourBotPrepare;
			}
		}
		else if( WiiRenderSmokeLevelWaitExpired() )
		{
			WiiRenderSmokeSetFailure( TEXT("map tour level did not load within 1200 ticks") );
			GPhase = WRS_Done;
		}
		break;

	case WRS_TourBotPrepare:
		WiiRenderSmokeKeepPlayerAlive( Player );
		if( !Player || !WiiRenderSmokeIsMap( Level, GTourMaps[GTourIndex] ) )
		{
			WiiRenderSmokeSetFailure( TEXT("map tour bot view unavailable") );
			GPhase = WRS_Done;
			break;
		}
		if( WiiRenderSmokeSetTourBotView( Player, Level ) )
		{
			GTourWaitTicks = 0;
			GPhase = WRS_TourBotCapture;
		}
		else if( ++GTourWaitTicks>1200 )
		{
			WiiRenderSmokeSetFailure( TEXT("map tour has no living bot") );
			GPhase = WRS_Done;
		}
		break;

	case WRS_TourBotCapture:
		WiiRenderSmokeKeepPlayerAlive( Player );
		// A tween keeps the mesh detail of the last draw, so a camera cut needs time.
		if( ++GTourWaitTicks<20 )
			break;
		if( !Player || !WiiRenderSmokeIsMap( Level, GTourMaps[GTourIndex] ) )
		{
			WiiRenderSmokeSetFailure( TEXT("map tour bot view unavailable") );
			GPhase = WRS_Done;
			break;
		}
		if( WiiRenderSmokeFindBot( Level, WiiRenderSmokeGetBotClass(), GTourBotName ) )
		{
			char ShotName[64];
			snprintf( ShotName, sizeof(ShotName), "tour-%s-bot", appToAnsi(GTourMaps[GTourIndex]) );
			WiiRenderSmokeShot( Viewport, ShotName );
			++GTourIndex;
			WiiRenderSmokeStartTourMap( Game );
		}
		else
		{
			GPhase = WRS_TourBotPrepare;
			if( ++GTourWaitTicks>1200 )
			{
				WiiRenderSmokeSetFailure( TEXT("map tour bot view timed out") );
				GPhase = WRS_Done;
			}
		}
		break;

	default:
		break;
	}

	if( GPhase==WRS_Done )
		WiiRenderSmokeFinish( Engine );
	return GFinished;
	unguard;
}
