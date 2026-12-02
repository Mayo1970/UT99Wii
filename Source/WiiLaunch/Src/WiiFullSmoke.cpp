#include "Engine.h"
#include "FMallocWii.h"
#include "UnCon.h"

#include <gccore.h>
#include <stdio.h>

enum EWiiFullSmokePhase
{
	WFS_Boot,
	WFS_MenuWait,
	WFS_GameMenuOpen,
	WFS_BotmatchWait,
	WFS_Configure,
	WFS_MapWait,
	WFS_MatchWait,
	WFS_Play,
	WFS_ResultsWait,
	WFS_QuitMenuWait,
	WFS_QuitGameOpen,
	WFS_QuitConfirm,
	WFS_QuitWait,
	WFS_FailEscape,
	WFS_FailMenuWait,
	WFS_Done
};

struct FWiiFullSmokeBotSample
{
	APawn* Pawn;
	FVector LastLocation;
	FLOAT Travelled;
};

static EWiiFullSmokePhase GFullPhase = WFS_Boot;
static const TCHAR* GFullFailure = NULL;
static UClass* GFullBotClass = NULL;
static UBOOL GFullInitialized = 0;
static UBOOL GFullFinished = 0;
static UBOOL GFullMenuReached = 0;
static UBOOL GFullBotmatchReached = 0;
static UBOOL GFullMatchReached = 0;
static UBOOL GFullResultsReached = 0;
static UBOOL GFullQuitReached = 0;
static UBOOL GFullLimitReached = 0;
static UBOOL GFullAnyFrag = 0;
static UBOOL GFullAnyBotMoved = 0;
static UBOOL GFullFireHeld = 0;
static UBOOL GFullForwardHeld = 0;
static UBOOL GFullStrafeHeld = 0;
static UBOOL GFullStrafeRight = 0;
static DOUBLE GFullPhaseStart = 0.0;
static DOUBLE GFullIntroStart = 0.0;
static DOUBLE GFullNextFire = 0.0;
static DOUBLE GFullNextTurn = 0.0;
static DOUBLE GFullNextStrafe = 0.0;
static FLOAT GFullNextSampleTime = 0.f;
static INT GFullNextPlayLine = 10;
static INT GFullStartRemaining = 0;
static INT GFullPlayedSeconds = 0;
static FLOAT GFullPlayerScore = 0.f;
static FLOAT GFullBestBotScore = 0.f;
static FVector GFullFirstBotLocation(0.f,0.f,0.f);
static UBOOL GFullHaveFirstBotLocation = 0;
static TArray<FWiiFullSmokeBotSample> GFullBotSamples;

static UBOOL GFullStepDone = 0;
static INT GFullFailQuits = 0;

static void WiiFullSmokeEnter( EWiiFullSmokePhase Phase )
{
	GFullStepDone = 0;
	GFullPhase = Phase;
	GFullPhaseStart = appSeconds();
}

void WiiFullSmokeSetFailure( const TCHAR* Reason )
{
	if( !GFullFailure )
		GFullFailure = Reason;
}

static UBOOL WiiFullSmokeTimedOut( DOUBLE Seconds )
{
	return appSeconds() - GFullPhaseStart > Seconds;
}

static UProperty* WiiFullSmokeProperty( UObject* Object, const TCHAR* Name )
{
	return Object && Object->GetClass() ? FindField<UProperty>( Object->GetClass(), Name ) : NULL;
}

static UObject* WiiFullSmokeObjectField( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiFullSmokeProperty( Object, Name );
	return Property ? *(UObject**)((BYTE*)Object + Property->Offset) : NULL;
}

static FString* WiiFullSmokeStringField( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiFullSmokeProperty( Object, Name );
	return Property ? (FString*)((BYTE*)Object + Property->Offset) : NULL;
}

static INT* WiiFullSmokeIntField( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiFullSmokeProperty( Object, Name );
	return Property ? (INT*)((BYTE*)Object + Property->Offset) : NULL;
}

static FLOAT* WiiFullSmokeFloatField( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiFullSmokeProperty( Object, Name );
	return Property ? (FLOAT*)((BYTE*)Object + Property->Offset) : NULL;
}

static UBOOL WiiFullSmokeBoolField( UObject* Object, const TCHAR* Name, UBOOL& Found )
{
	Found = 0;
	UBoolProperty* Property = Cast<UBoolProperty>( WiiFullSmokeProperty( Object, Name ) );
	if( !Property )
		return 0;
	Found = 1;
	DWORD Value = *(DWORD*)((BYTE*)Object + Property->Offset);
	return (Value & Property->BitMask) != 0;
}

static UBOOL WiiFullSmokeCallNoArgs( UObject* Object, const TCHAR* Name )
{
	if( !Object )
		return 0;
	UFunction* Function = Object->FindFunction( FName(Name) );
	if( !Function )
		return 0;
	Object->ProcessEvent( Function, NULL );
	return 1;
}

static UBOOL WiiFullSmokeCallInt( UObject* Object, const TCHAR* Name, INT Value )
{
	if( !Object )
		return 0;
	UFunction* Function = Object->FindFunction( FName(Name) );
	if( !Function )
		return 0;
	Object->ProcessEvent( Function, &Value );
	return 1;
}

static UBOOL WiiFullSmokeCallString( UObject* Object, const TCHAR* Name, const TCHAR* Value )
{
	if( !Object )
		return 0;
	UFunction* Function = Object->FindFunction( FName(Name) );
	if( !Function )
		return 0;
	FString Text(Value);
	Object->ProcessEvent( Function, &Text );
	return 1;
}

static UBOOL WiiFullSmokeIsClass( UObject* Object, const TCHAR* ClassName )
{
	return Object && Object->GetClass() && appStricmp( Object->GetClass()->GetName(), ClassName )==0;
}

static UObject* WiiFullSmokeFindClass( const TCHAR* ClassName )
{
	for( TObjectIterator<UObject> It; It; ++It )
	{
		if( WiiFullSmokeIsClass( *It, ClassName ) && (*It)->GetClass()->GetDefaultObject()!=*It && !(*It)->IsPendingKill() )
			return *It;
	}
	return NULL;
}

static UObject* WiiFullSmokeFindOwnerWithObjectField( const TCHAR* FieldName, UObject*& Value )
{
	Value = NULL;
	for( TObjectIterator<UObject> It; It; ++It )
	{
		if( (*It)->GetClass()->GetDefaultObject()==*It || (*It)->IsPendingKill() )
			continue;
		if( WiiFullSmokeProperty( *It, FieldName ) )
		{
			Value = WiiFullSmokeObjectField( *It, FieldName );
			if( Value )
				return *It;
		}
	}
	return NULL;
}

static UBOOL WiiFullSmokeVisible( UObject* Window )
{
	UBOOL Found = 0;
	return WiiFullSmokeBoolField( Window, TEXT("bWindowVisible"), Found ) && Found;
}

static UBOOL WiiFullSmokeMenuActive( UViewport* Viewport, UBOOL& Found )
{
	return WiiFullSmokeBoolField( Viewport ? Viewport->Console : NULL, TEXT("bUWindowActive"), Found );
}

static UBOOL WiiFullSmokeKey( UEngine* Engine, EInputKey Key, EInputAction Action )
{
	if( !Engine || !Engine->Client || !Engine->Client->Viewports.Num() )
		return 0;
	UViewport* Viewport = Engine->Client->Viewports(0);
	return Engine->InputEvent( Viewport, Key, Action, 0.f );
}

static void WiiFullSmokeTap( UEngine* Engine, EInputKey Key )
{
	WiiFullSmokeKey( Engine, Key, IST_Press );
	WiiFullSmokeKey( Engine, Key, IST_Release );
}

static void WiiFullSmokeEscape( UEngine* Engine )
{
	WiiFullSmokeTap( Engine, IK_Escape );
}

static UBOOL WiiFullSmokeMoveMouse( UEngine* Engine, FLOAT X, FLOAT Y )
{
	if( !Engine || !Engine->Client || !Engine->Client->Viewports.Num() )
		return 0;
	UViewport* Viewport = Engine->Client->Viewports(0);
	UObject* Console = Viewport->Console;
	FLOAT* MouseX = WiiFullSmokeFloatField( Console, TEXT("MouseX") );
	FLOAT* MouseY = WiiFullSmokeFloatField( Console, TEXT("MouseY") );
	FLOAT* MouseScale = WiiFullSmokeFloatField( Console, TEXT("MouseScale") );
	if( !MouseX || !MouseY || !MouseScale || *MouseScale==0.f )
		return 0;
	Engine->InputEvent( Viewport, IK_MouseX, IST_Axis, (X-*MouseX)/(*MouseScale) );
	Engine->InputEvent( Viewport, IK_MouseY, IST_Axis, (*MouseY-Y)/(*MouseScale) );
	return 1;
}

static UBOOL WiiFullSmokeWindowRect( UObject* Window, FLOAT& Left, FLOAT& Top, FLOAT& Width, FLOAT& Height )
{
	Left = Top = 0.f;
	Width = Height = 0.f;
	if( !Window )
		return 0;
	UObject* Current = Window;
	for( INT Depth=0; Current && Depth<32; ++Depth )
	{
		FLOAT* WinLeft = WiiFullSmokeFloatField( Current, TEXT("WinLeft") );
		FLOAT* WinTop = WiiFullSmokeFloatField( Current, TEXT("WinTop") );
		FLOAT* WinWidth = WiiFullSmokeFloatField( Current, TEXT("WinWidth") );
		FLOAT* WinHeight = WiiFullSmokeFloatField( Current, TEXT("WinHeight") );
		if( !WinLeft || !WinTop || !WinWidth || !WinHeight )
			return 0;
		Left += *WinLeft;
		Top += *WinTop;
		if( Current==Window )
		{
			Width = *WinWidth;
			Height = *WinHeight;
		}
		Current = WiiFullSmokeObjectField( Current, TEXT("ParentWindow") );
	}
	return 1;
}

static INT GFullClickStage = 0;

static UBOOL WiiFullSmokeClickAt( UEngine* Engine, FLOAT X, FLOAT Y )
{
	if( !WiiFullSmokeMoveMouse( Engine, X, Y ) )
		return 0;
	GFullClickStage = 1;
	return 1;
}

// UWindow moves its cursor in PostRender, so press and release come on later frames, like a real mouse.
static UBOOL WiiFullSmokePumpClick( UEngine* Engine )
{
	switch( GFullClickStage )
	{
	case 0:
		return 0;
	case 1:
	case 3:
		++GFullClickStage;
		return 1;
	case 2:
		WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Press );
		++GFullClickStage;
		return 1;
	case 4:
		WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Release );
		++GFullClickStage;
		return 1;
	default:
		GFullClickStage = 0;
		return 1;
	}
}

static UObject* WiiFullSmokeMenuBar( UViewport* Viewport )
{
	UObject* Root = WiiFullSmokeObjectField( Viewport ? Viewport->Console : NULL, TEXT("Root") );
	return WiiFullSmokeObjectField( Root, TEXT("MenuBar") );
}

static UBOOL WiiFullSmokeClickMenuBarGame( UEngine* Engine )
{
	UViewport* Viewport = Engine && Engine->Client && Engine->Client->Viewports.Num()
		? Engine->Client->Viewports(0) : NULL;
	UObject* MenuBar = WiiFullSmokeMenuBar( Viewport );
	UObject* GameItem = WiiFullSmokeObjectField( MenuBar, TEXT("GameItem") );
	FLOAT Left, Top, Width, Height;
	FLOAT* ItemLeft = WiiFullSmokeFloatField( GameItem, TEXT("ItemLeft") );
	FLOAT* ItemWidth = WiiFullSmokeFloatField( GameItem, TEXT("ItemWidth") );
	if( !MenuBar || !GameItem || !ItemLeft || !ItemWidth || !WiiFullSmokeWindowRect( MenuBar, Left, Top, Width, Height ) )
		return 0;
	// UMenuMenuBar pulls the Game menu down when the menu is first created; a click would close it.
	if( WiiFullSmokeVisible( WiiFullSmokeObjectField( MenuBar, TEXT("Game") ) ) )
		return 1;
	return WiiFullSmokeClickAt( Engine, Left+*ItemLeft+*ItemWidth/2.f, Top+8.f );
}

static INT WiiFullSmokeListIndex( UObject* List, UObject* Wanted )
{
	if( !List || !Wanted )
		return INDEX_NONE;
	UObject* Item = WiiFullSmokeObjectField( List, TEXT("Next") );
	for( INT Index=0; Item && Item!=List && Index<4096; ++Index )
	{
		if( Item==Wanted )
			return Index;
		Item = WiiFullSmokeObjectField( Item, TEXT("Next") );
	}
	return INDEX_NONE;
}

static UBOOL WiiFullSmokeClickPulldownItem( UEngine* Engine, UObject* Menu, UObject* Item )
{
	UObject* Items = WiiFullSmokeObjectField( Menu, TEXT("Items") );
	INT Index = WiiFullSmokeListIndex( Items, Item );
	INT* ItemHeight = WiiFullSmokeIntField( Menu, TEXT("ItemHeight") );
	INT* VBorder = WiiFullSmokeIntField( Menu, TEXT("VBorder") );
	FLOAT Left, Top, Width, Height;
	if( Index<0 || !ItemHeight || !VBorder || !WiiFullSmokeWindowRect( Menu, Left, Top, Width, Height ) )
		return 0;
	return WiiFullSmokeClickAt( Engine, Left+Width/2.f, Top+*VBorder+(Index+0.5f)*(*ItemHeight) );
}

static UObject* WiiFullSmokeComboItemList( UObject* Combo )
{
	UObject* List = WiiFullSmokeObjectField( Combo, TEXT("List") );
	return WiiFullSmokeObjectField( List, TEXT("Items") );
}

static INT WiiFullSmokeFindComboItem( UObject* Combo, const TCHAR* FieldName, const TCHAR* Value )
{
	UObject* Items = WiiFullSmokeComboItemList( Combo );
	UObject* Item = Items ? WiiFullSmokeObjectField( Items, TEXT("Next") ) : NULL;
	for( INT Index=0; Item && Item!=Items && Index<4096; ++Index )
	{
		FString* ItemValue = WiiFullSmokeStringField( Item, FieldName );
		if( ItemValue && appStricmp( **ItemValue, Value )==0 )
			return Index;
		Item = WiiFullSmokeObjectField( Item, TEXT("Next") );
	}
	return INDEX_NONE;
}

static UBOOL WiiFullSmokeSetEditControl( UObject* Control, const TCHAR* Value )
{
	return WiiFullSmokeCallString( Control, TEXT("SetValue"), Value );
}

static UBOOL WiiFullSmokeSetMenuEdit( const TCHAR* FieldName, const TCHAR* Value, const TCHAR* ChangeFunction )
{
	UObject* Control = NULL;
	UObject* Owner = WiiFullSmokeFindOwnerWithObjectField( FieldName, Control );
	if( !Control || !Owner || !WiiFullSmokeSetEditControl( Control, Value ) )
		return 0;
	return WiiFullSmokeCallNoArgs( Owner, ChangeFunction );
}

static void WiiFullSmokeMem( const TCHAR* Phase )
{
	FMallocWii& Malloc = appWiiMalloc();
	printf( "UTW_FULL mem %s MEM1_free=%u MEM2_free=%u\n", appToAnsi(Phase),
		(DWORD)Malloc.Mem1Free(), (DWORD)Malloc.Mem2Free() );
	fflush( stdout );
}

static void WiiFullSmokeShot( UViewport* Viewport, const char* Name )
{
	for( INT i=0; i<3; ++i )
		Viewport->Repaint( 1 );
	printf( "UTW_SHOT %s\n", Name );
	fflush( stdout );
	for( INT i=0; i<180; ++i )
		VIDEO_WaitVSync();
}

static UBOOL WiiFullSmokeIsMap( ULevel* Level, const TCHAR* Name )
{
	return Level && Level->GetOuter() && appStricmp( Level->GetOuter()->GetName(), Name )==0;
}

static UClass* WiiFullSmokeGetBotClass()
{
	if( !GFullBotClass )
		GFullBotClass = UObject::StaticLoadClass( APawn::StaticClass(), NULL, TEXT("Botpack.Bot"), NULL, LOAD_NoWarn, NULL );
	return GFullBotClass;
}

static INT WiiFullSmokeLivingBots( ULevel* Level, UClass* BotClass )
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

static FLOAT WiiFullSmokeScore( APawn* Pawn )
{
	return Pawn && Pawn->PlayerReplicationInfo ? Pawn->PlayerReplicationInfo->Score : 0.f;
}

static void WiiFullSmokeRecordBots( ULevel* Level, UClass* BotClass, FLOAT& BestScore, INT& LivingCount )
{
	BestScore = 0.f;
	LivingCount = 0;
	GFullHaveFirstBotLocation = 0;
	if( !Level || !BotClass )
		return;
	for( INT i=0; i<Level->Actors.Num(); ++i )
	{
		APawn* Pawn = Cast<APawn>( Level->Actors(i) );
		if( !Pawn || Pawn->bDeleteMe || !Pawn->IsA(BotClass) )
			continue;
		FLOAT Score = WiiFullSmokeScore( Pawn );
		BestScore = Max( BestScore, Score );
		if( Score>=1.f )
			GFullAnyFrag = 1;
		if( Pawn->Health<=0 )
			continue;
		++LivingCount;
		INT SampleIndex = INDEX_NONE;
		for( INT j=0; j<GFullBotSamples.Num(); ++j )
			if( GFullBotSamples(j).Pawn==Pawn )
			{
				SampleIndex = j;
				break;
			}
		if( SampleIndex==INDEX_NONE )
		{
			FWiiFullSmokeBotSample Sample;
			Sample.Pawn = Pawn;
			Sample.LastLocation = Pawn->Location;
			Sample.Travelled = 0.f;
			GFullBotSamples.AddItem( Sample );
		}
		else
		{
			FWiiFullSmokeBotSample& Sample = GFullBotSamples(SampleIndex);
			FLOAT Step = (Pawn->Location-Sample.LastLocation).Size();
			if( Step<64.f )
				Sample.Travelled += Step;
			if( Sample.Travelled>32.f )
				GFullAnyBotMoved = 1;
			Sample.LastLocation = Pawn->Location;
		}
		if( !GFullHaveFirstBotLocation )
		{
			GFullFirstBotLocation = Pawn->Location;
			GFullHaveFirstBotLocation = 1;
		}
	}
}

static UBOOL WiiFullSmokeConfigure( UGameEngine* Game, UClass* DeathMatchClass )
{
	UObject* GameCombo = NULL;
	UObject* StartPage = WiiFullSmokeFindOwnerWithObjectField( TEXT("GameCombo"), GameCombo );
	if( !GameCombo || !StartPage || !DeathMatchClass )
		return 0;

	// Combos are set through their own selector, which sends the same DE_Change a list click sends.
	// Only a value that differs is changed: a game change clears the map list and logs a failed load of ".Screenshot" (upstream).
	FString* GameName = WiiFullSmokeStringField( DeathMatchClass->GetDefaultObject(), TEXT("GameName") );
	FString* CurrentGame = WiiFullSmokeStringField( WiiFullSmokeObjectField( GameCombo, TEXT("EditBox") ), TEXT("Value") );
	if( !GameName || !CurrentGame )
		return 0;
	if( appStricmp( **CurrentGame, **GameName )!=0 )
	{
		INT GameIndex = WiiFullSmokeFindComboItem( GameCombo, TEXT("Value"), **GameName );
		if( GameIndex==INDEX_NONE || !WiiFullSmokeCallInt( GameCombo, TEXT("SetSelectedIndex"), GameIndex ) )
			return 0;
	}

	UObject* MapCombo = WiiFullSmokeObjectField( StartPage, TEXT("MapCombo") );
	FString* CurrentMap = WiiFullSmokeStringField( WiiFullSmokeObjectField( MapCombo, TEXT("EditBox") ), TEXT("Value2") );
	if( !CurrentMap )
		return 0;
	if( appStricmp( **CurrentMap, TEXT("DM-Deck16][.unr") )!=0 )
	{
		INT MapIndex = WiiFullSmokeFindComboItem( MapCombo, TEXT("Value2"), TEXT("DM-Deck16][.unr") );
		if( MapIndex==INDEX_NONE || !WiiFullSmokeCallInt( MapCombo, TEXT("SetSelectedIndex"), MapIndex ) )
			return 0;
	}

	UObject* BotmatchClient = NULL;
	UObject* StartButton = NULL;
	UObject* BotmatchWindow = WiiFullSmokeFindClass( TEXT("UTBotmatchWindow") );
	if( BotmatchWindow )
		BotmatchClient = WiiFullSmokeObjectField( BotmatchWindow, TEXT("ClientArea") );
	if( !BotmatchClient )
	{
		UObject* Owner = WiiFullSmokeFindOwnerWithObjectField( TEXT("StartButton"), StartButton );
		BotmatchClient = Owner;
	}
	if( !BotmatchClient )
		return 0;

	FString* GameType = WiiFullSmokeStringField( BotmatchClient, TEXT("GameType") );
	FString* Map = WiiFullSmokeStringField( BotmatchClient, TEXT("Map") );
	UProperty* GameClassProperty = WiiFullSmokeProperty( BotmatchClient, TEXT("GameClass") );
	UObject** GameClassField = GameClassProperty ? (UObject**)((BYTE*)BotmatchClient + GameClassProperty->Offset) : NULL;
	if( !GameType || !Map || !GameClassField || *GameClassField!=DeathMatchClass
		|| appStricmp( **GameType, TEXT("Botpack.DeathMatchPlus") )!=0
		|| appStrnicmp( **Map, TEXT("DM-Deck16]["), 11 )!=0 )
		return 0;

	// Numeric fields use their real controls and change handlers; Start remains a mouse click through UWindow.
	if( !WiiFullSmokeSetMenuEdit( TEXT("TimeEdit"), TEXT("2"), TEXT("TimeChanged") )
		|| !WiiFullSmokeSetMenuEdit( TEXT("FragEdit"), TEXT("0"), TEXT("FragChanged") )
		|| !WiiFullSmokeSetMenuEdit( TEXT("NumBotsEdit"), TEXT("4"), TEXT("NumBotsChanged") ) )
		return 0;

	UObject** StartButtonField = NULL;
	UProperty* StartButtonProperty = WiiFullSmokeProperty( BotmatchClient, TEXT("StartButton") );
	if( StartButtonProperty )
		StartButtonField = (UObject**)((BYTE*)BotmatchClient + StartButtonProperty->Offset);
	if( !StartButtonField || !*StartButtonField )
		return 0;
	FLOAT Left, Top, Width, Height;
	if( !WiiFullSmokeWindowRect( *StartButtonField, Left, Top, Width, Height ) )
		return 0;
	return WiiFullSmokeClickAt( Game, Left+Width/2.f, Top+Height/2.f );
}

static void WiiFullSmokeStopPlayInput( UEngine* Engine )
{
	if( GFullFireHeld )
		WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Release );
	if( GFullForwardHeld )
		WiiFullSmokeKey( Engine, IK_W, IST_Release );
	if( GFullStrafeHeld )
		WiiFullSmokeKey( Engine, GFullStrafeRight ? IK_D : IK_A, IST_Release );
	GFullFireHeld = 0;
	GFullForwardHeld = 0;
	GFullStrafeHeld = 0;
}

static UBOOL WiiFullSmokeCheckTimeout( DOUBLE Seconds, const TCHAR* Reason )
{
	if( !WiiFullSmokeTimedOut( Seconds ) )
		return 0;
	WiiFullSmokeSetFailure( Reason );
	// A broken menu must not keep the run alive until the script timeout.
	if( ++GFullFailQuits>3 )
	{
		GIsRequestingExit = 1;
		WiiFullSmokeEnter( WFS_Done );
	}
	else
		WiiFullSmokeEnter( WFS_FailEscape );
	return 1;
}

static void WiiFullSmokePrintPlay( ULevel* Level, APlayerPawn* Player, INT LivingBots, FLOAT BestBotScore )
{
	FLOAT PlayerScore = WiiFullSmokeScore( Player );
	GFullPlayerScore = PlayerScore;
	GFullBestBotScore = Max( GFullBestBotScore, BestBotScore );
	if( PlayerScore>=1.f || BestBotScore>=1.f )
		GFullAnyFrag = 1;
	ALevelInfo* Info = Level ? Level->GetLevelInfo() : NULL;
	if( !Info || Info->TimeSeconds<GFullNextSampleTime )
		return;
	GFullNextSampleTime = Info->TimeSeconds + 1.f;
	INT* RemainingInt = WiiFullSmokeIntField( Info->Game, TEXT("RemainingTime") );
	if( RemainingInt )
		GFullPlayedSeconds = Max( GFullPlayedSeconds, GFullStartRemaining-*RemainingInt );
	if( GFullPlayedSeconds>=GFullNextPlayLine )
	{
		FVector Position(0.f,0.f,0.f);
		if( GFullHaveFirstBotLocation )
			Position = GFullFirstBotLocation;
		FLOAT Frags = 0.f;
		for( INT i=0; Level && i<Level->Actors.Num(); ++i )
		{
			APawn* Pawn = Cast<APawn>( Level->Actors(i) );
			if( Pawn && !Pawn->bDeleteMe && Pawn->PlayerReplicationInfo )
				Frags += Max( 0.f, Pawn->PlayerReplicationInfo->Score );
		}
		printf( "UTW_FULL play t=%d bots=%d frags=%.0f player=%.0f bestbot=%.0f bot_pos=%.0f,%.0f,%.0f moved=%s\n",
			GFullPlayedSeconds, LivingBots, Frags, PlayerScore, GFullBestBotScore,
			Position.X, Position.Y, Position.Z, GFullAnyBotMoved ? "yes" : "no" );
		fflush( stdout );
		GFullNextPlayLine += 10;
	}
}

static UBOOL WiiFullSmokeClickGameItem( UEngine* Engine, const TCHAR* FieldName )
{
	UViewport* Viewport = Engine && Engine->Client && Engine->Client->Viewports.Num()
		? Engine->Client->Viewports(0) : NULL;
	UObject* MenuBar = WiiFullSmokeMenuBar( Viewport );
	UObject* GameMenu = WiiFullSmokeObjectField( MenuBar, TEXT("Game") );
	UObject* Item = WiiFullSmokeObjectField( GameMenu, FieldName );
	if( !GameMenu || !Item || !WiiFullSmokeVisible(GameMenu) )
		return 0;
	return WiiFullSmokeClickPulldownItem( Engine, GameMenu, Item );
}

static void WiiFullSmokeBeginFailQuit( UEngine* Engine )
{
	WiiFullSmokeStopPlayInput( Engine );
	WiiFullSmokeEnter( WFS_FailEscape );
}

UBOOL WiiFullSmokeTick( UEngine* Engine )
{
	guard(WiiFullSmokeTick);
	if( GFullFinished )
		return GFullPhase==WFS_Done;
	if( !GFullInitialized )
	{
		GFullInitialized = 1;
		GFullPhaseStart = appSeconds();
	}
	UGameEngine* Game = Cast<UGameEngine>( Engine );
	UViewport* Viewport = Engine && Engine->Client && Engine->Client->Viewports.Num()
		? Engine->Client->Viewports(0) : NULL;
	APlayerPawn* Player = Viewport ? Viewport->Actor : NULL;
	ULevel* Level = Game ? Game->GLevel : NULL;
	ALevelInfo* Info = Level ? Level->GetLevelInfo() : NULL;

	if( GIsCriticalError )
		WiiFullSmokeSetFailure( TEXT("critical engine error") );

	if( WiiFullSmokePumpClick( Engine ) )
		return 0;

	if( GFullFailure && GFullPhase<WFS_QuitMenuWait )
		WiiFullSmokeBeginFailQuit( Engine );

	switch( GFullPhase )
	{
	case WFS_Boot:
		if( WiiFullSmokeIsMap( Level, TEXT("CityIntro") ) )
		{
			if( GFullIntroStart==0.0 )
				GFullIntroStart = appSeconds();
			if( appSeconds()-GFullIntroStart>=5.0 )
			{
				WiiFullSmokeEscape( Engine );
				WiiFullSmokeEnter( WFS_MenuWait );
			}
		}
		else if( WiiFullSmokeCheckTimeout( 120.0, TEXT("CityIntro did not load within 120 seconds") ) )
			break;
		break;

	case WFS_MenuWait:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiFullSmokeMenuActive( Viewport, Found );
		if( Found && Active )
		{
			GFullMenuReached = 1;
			printf( "UTW_FULL menu\n" );
			WiiFullSmokeMem( TEXT("menu") );
			WiiFullSmokeShot( Viewport, "menu" );
			WiiFullSmokeEnter( WFS_GameMenuOpen );
		}
		else if( !Found )
		{
			WiiFullSmokeSetFailure( TEXT("UWindow active field unavailable") );
			WiiFullSmokeBeginFailQuit( Engine );
		}
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("main menu did not open after Escape") );
		break;
	}

	case WFS_GameMenuOpen:
		if( WiiFullSmokeClickMenuBarGame( Engine ) )
			WiiFullSmokeEnter( WFS_BotmatchWait );
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("Game menu bar item unavailable") );
		break;

	case WFS_BotmatchWait:
	{
		UObject* BotmatchWindow = WiiFullSmokeFindClass( TEXT("UTBotmatchWindow") );
		if( BotmatchWindow && WiiFullSmokeVisible(BotmatchWindow) )
		{
			GFullBotmatchReached = 1;
			printf( "UTW_FULL botmatch-window\n" );
			WiiFullSmokeMem( TEXT("botmatch-window") );
			WiiFullSmokeShot( Viewport, "botmatch-window" );
			WiiFullSmokeEnter( WFS_Configure );
		}
		else if( !GFullStepDone && WiiFullSmokeClickGameItem( Engine, TEXT("Botmatch") ) )
			GFullStepDone = 1;
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("botmatch window did not open") );
		break;
	}

	case WFS_Configure:
	{
		UClass* DeathMatchClass = UObject::StaticLoadClass( AGameInfo::StaticClass(), NULL,
			TEXT("Botpack.DeathMatchPlus"), NULL, LOAD_NoWarn, NULL );
		if( WiiFullSmokeConfigure( Game, DeathMatchClass ) )
			WiiFullSmokeEnter( WFS_MapWait );
		else
			WiiFullSmokeCheckTimeout( 45.0, TEXT("DeathMatch, Deck16, or start control unavailable") );
		break;
	}

	case WFS_MapWait:
		if( WiiFullSmokeIsMap( Level, TEXT("DM-Deck16][") ) )
		{
			UClass* DeathMatchClass = UObject::StaticLoadClass( AGameInfo::StaticClass(), NULL,
				TEXT("Botpack.DeathMatchPlus"), NULL, LOAD_NoWarn, NULL );
			AGameInfo* Match = Info ? Info->Game : NULL;
			INT* TimeLimit = WiiFullSmokeIntField( Match, TEXT("TimeLimit") );
			INT* FragLimit = WiiFullSmokeIntField( Match, TEXT("FragLimit") );
			if( !Match || !DeathMatchClass || Match->GetClass()!=DeathMatchClass || !TimeLimit || *TimeLimit!=2
				|| !FragLimit || *FragLimit!=0 )
			{
				WiiFullSmokeSetFailure( TEXT("match did not load with DeathMatchPlus, TimeLimit=2, FragLimit=0") );
				WiiFullSmokeBeginFailQuit( Engine );
				break;
			}
			WiiFullSmokeEnter( WFS_MatchWait );
		}
		else
			WiiFullSmokeCheckTimeout( 180.0, TEXT("DM-Deck16][ did not load within 180 seconds") );
		break;

	case WFS_MatchWait:
	{
		AGameInfo* Match = Info ? Info->Game : NULL;
		INT* CountDown = WiiFullSmokeIntField( Match, TEXT("CountDown") );
		INT* Remaining = WiiFullSmokeIntField( Match, TEXT("RemainingTime") );
		INT* NumBots = WiiFullSmokeIntField( Match, TEXT("NumBots") );
		INT LivingBots = WiiFullSmokeLivingBots( Level, WiiFullSmokeGetBotClass() );
		if( Player && !(Player->bReadyToPlay!=0) && appSeconds()>=GFullNextFire )
		{
			WiiFullSmokeTap( Engine, IK_LeftMouse );
			GFullNextFire = appSeconds()+1.0;
		}
		if( Match && CountDown && *CountDown==0 && Remaining && *Remaining==120 && LivingBots>=4 && NumBots && *NumBots==4 )
		{
			GFullMatchReached = 1;
			GFullStartRemaining = *Remaining;
			GFullNextSampleTime = Info ? Info->TimeSeconds : 0.f;
			GFullNextPlayLine = 10;
			GFullPlayedSeconds = 0;
			GFullBestBotScore = 0.f;
			GFullPlayerScore = WiiFullSmokeScore( Player );
			printf( "UTW_FULL match-start\n" );
			WiiFullSmokeMem( TEXT("match-start") );
			WiiFullSmokeShot( Viewport, "in-game" );
			GFullForwardHeld = 1;
			GFullFireHeld = 1;
			WiiFullSmokeKey( Engine, IK_W, IST_Press );
			WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Press );
			GFullNextTurn = appSeconds()+2.0;
			GFullNextStrafe = appSeconds()+2.0;
			WiiFullSmokeEnter( WFS_Play );
		}
		else if( !Match || !CountDown || !Remaining || !NumBots )
		{
			WiiFullSmokeSetFailure( TEXT("DeathMatch match state unavailable") );
			WiiFullSmokeBeginFailQuit( Engine );
		}
		else
			WiiFullSmokeCheckTimeout( 90.0, TEXT("standalone match did not start after Fire") );
		break;
	}

	case WFS_Play:
	{
		AGameInfo* Match = Info ? Info->Game : NULL;
		UBOOL FoundEnded = 0;
		UBOOL Ended = WiiFullSmokeBoolField( Match, TEXT("bGameEnded"), FoundEnded );
		FLOAT BestBotScore = 0.f;
		INT LivingBots = 0;
		WiiFullSmokeRecordBots( Level, WiiFullSmokeGetBotClass(), BestBotScore, LivingBots );
		WiiFullSmokePrintPlay( Level, Player, LivingBots, BestBotScore );
		GFullBestBotScore = Max( GFullBestBotScore, BestBotScore );
		if( Player && Player->Health<=0 && GFullFireHeld )
		{
			WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Release );
			GFullFireHeld = 0;
		}
		if( Player && Player->Health<=0 && appSeconds()>=GFullNextFire )
		{
			WiiFullSmokeTap( Engine, IK_LeftMouse );
			GFullNextFire = appSeconds()+1.5;
		}
		if( Player && Player->Health>0 && !GFullForwardHeld )
		{
			WiiFullSmokeKey( Engine, IK_W, IST_Press );
			GFullForwardHeld = 1;
		}
		if( Player && Player->Health>0 && !GFullStrafeHeld )
		{
			GFullStrafeRight = ((GFullPlayedSeconds/4)%2)!=0;
			WiiFullSmokeKey( Engine, GFullStrafeRight ? IK_D : IK_A, IST_Press );
			GFullStrafeHeld = 1;
		}
		else if( Player && Player->Health>0 && appSeconds()>=GFullNextStrafe )
		{
			WiiFullSmokeKey( Engine, GFullStrafeRight ? IK_D : IK_A, IST_Release );
			GFullStrafeRight = !GFullStrafeRight;
			WiiFullSmokeKey( Engine, GFullStrafeRight ? IK_D : IK_A, IST_Press );
			GFullNextStrafe = appSeconds()+2.0;
		}
		if( Player && Player->Health>0 && !GFullFireHeld )
		{
			WiiFullSmokeKey( Engine, IK_LeftMouse, IST_Press );
			GFullFireHeld = 1;
		}
		if( Player && Player->Health>0 && appSeconds()>=GFullNextTurn )
		{
			Engine->InputEvent( Viewport, IK_MouseX, IST_Axis, (GFullPlayedSeconds%8)<4 ? 18.f : -18.f );
			GFullNextTurn = appSeconds()+0.5;
		}
		if( FoundEnded && Ended )
		{
			INT* Remaining = WiiFullSmokeIntField( Match, TEXT("RemainingTime") );
			INT* TimeLimit = WiiFullSmokeIntField( Match, TEXT("TimeLimit") );
			if( Remaining && *Remaining<=0 && TimeLimit && *TimeLimit==2 )
			{
				GFullLimitReached = 1;
				GFullPlayedSeconds = GFullStartRemaining;
			}
			else
				WiiFullSmokeSetFailure( TEXT("match ended before its 2 minute time limit") );
			WiiFullSmokeStopPlayInput( Engine );
			WiiFullSmokeEnter( WFS_ResultsWait );
		}
		else
			WiiFullSmokeCheckTimeout( 600.0, TEXT("2 minute DeathMatch did not end") );
		break;
	}

	case WFS_ResultsWait:
		// PlayerPawn state GameEnded shows the scoreboard when the game ends.
		if( !GFullResultsReached && Player && Player->bShowScores && Player->GetStateFrame() && Player->GetStateFrame()->StateNode
			&& appStricmp( Player->GetStateFrame()->StateNode->GetName(), TEXT("GameEnded") )==0 )
		{
			GFullResultsReached = 1;
			GFullPlayerScore = WiiFullSmokeScore( Player );
			printf( "UTW_FULL results player=%.0f bestbot=%.0f\n", GFullPlayerScore, GFullBestBotScore );
			WiiFullSmokeMem( TEXT("results") );
			WiiFullSmokeShot( Viewport, "results" );
			GFullPhaseStart = appSeconds();
		}
		else if( !GFullResultsReached )
			WiiFullSmokeCheckTimeout( 15.0, TEXT("results scoreboard was not shown") );
		else if( appSeconds()-GFullPhaseStart>=5.0 )
		{
			WiiFullSmokeEscape( Engine );
			WiiFullSmokeEnter( WFS_QuitMenuWait );
		}
		break;

	case WFS_QuitMenuWait:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiFullSmokeMenuActive( Viewport, Found );
		if( Found && Active )
		{
			if( WiiFullSmokeClickMenuBarGame( Engine ) )
				WiiFullSmokeEnter( WFS_QuitGameOpen );
			else
				WiiFullSmokeCheckTimeout( 15.0, TEXT("Game menu unavailable for quit") );
		}
		else if( WiiFullSmokeCheckTimeout( 15.0, TEXT("Escape did not open the quit menu") ) )
			break;
		break;
	}

	case WFS_QuitGameOpen:
		if( WiiFullSmokeClickGameItem( Engine, TEXT("Quit") ) )
		{
			WiiFullSmokeEnter( WFS_QuitConfirm );
		}
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("Game Quit menu item unavailable") );
		break;

	case WFS_QuitConfirm:
		if( WiiFullSmokeFindClass( TEXT("UWindowMessageBox") ) )
		{
			WiiFullSmokeTap( Engine, IK_Enter );
			WiiFullSmokeEnter( WFS_QuitWait );
		}
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("Quit confirmation dialog unavailable") );
		break;

	case WFS_QuitWait:
		if( GIsRequestingExit )
		{
			GFullQuitReached = 1;
			printf( "UTW_FULL quit\n" );
			fflush( stdout );
			WiiFullSmokeEnter( WFS_Done );
		}
		else
			WiiFullSmokeCheckTimeout( 15.0, TEXT("menu quit did not request engine exit") );
		break;

	case WFS_FailEscape:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiFullSmokeMenuActive( Viewport, Found );
		if( Found && Active )
		{
			if( WiiFullSmokeClickMenuBarGame( Engine ) )
				WiiFullSmokeEnter( WFS_QuitGameOpen );
			else
				WiiFullSmokeCheckTimeout( 10.0, TEXT("could not reach Game menu to exit") );
		}
		else
		{
			WiiFullSmokeEscape( Engine );
			WiiFullSmokeEnter( WFS_FailMenuWait );
		}
		break;
	}

	case WFS_FailMenuWait:
	{
		UBOOL Found = 0;
		UBOOL Active = WiiFullSmokeMenuActive( Viewport, Found );
		if( Found && Active )
		{
			if( WiiFullSmokeClickMenuBarGame( Engine ) )
				WiiFullSmokeEnter( WFS_QuitGameOpen );
			else
				WiiFullSmokeCheckTimeout( 10.0, TEXT("could not reach Game menu to exit") );
		}
		else
			WiiFullSmokeCheckTimeout( 10.0, TEXT("could not open a menu to exit") );
		break;
	}

	default:
		break;
	}

	return GFullPhase==WFS_Done;
	unguard;
}

void WiiFullSmokeFinish( UEngine* Engine )
{
	guard(WiiFullSmokeFinish);
	if( GFullFinished )
		return;
	GFullFinished = 1;
	if( GIsCriticalError )
		WiiFullSmokeSetFailure( TEXT("critical engine error") );
	if( !GFullMenuReached || !GFullBotmatchReached || !GFullMatchReached || !GFullResultsReached || !GFullQuitReached )
		WiiFullSmokeSetFailure( TEXT("one or more required phases were not reached") );
	if( !GFullLimitReached || GFullPlayedSeconds<120 )
		WiiFullSmokeSetFailure( TEXT("match played less than 120 game seconds") );
	if( !GFullAnyFrag )
		WiiFullSmokeSetFailure( TEXT("no frag was scored in the match") );
	if( !GFullAnyBotMoved )
		WiiFullSmokeSetFailure( TEXT("no bot movement was observed") );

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
		WiiFullSmokeSetFailure( TEXT("heap check failed") );

	if( GFullFailure )
		printf( "UTW_FULL FAIL: %s\n", appToAnsi(GFullFailure) );
	else
		printf( "UTW_FULL PASS\n" );
	fflush( stdout );
	unguard;
}
