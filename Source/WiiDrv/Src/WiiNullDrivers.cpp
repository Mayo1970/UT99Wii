#include "WiiDrv.h"
#ifdef WII_PROFILE
#include "FWiiProfile.h"
extern void WiiProfilePrintCurrentWindow();
#endif
#include "WiiVideo.h"
#include "WiiInput.h"

IMPLEMENT_CLASS(UWiiViewport);
IMPLEMENT_CLASS(UWiiClient);
IMPLEMENT_CLASS(UNullRenderDevice);
IMPLEMENT_CLASS(UNullAudioSubsystem);

void UWiiClient::StaticConstructor()
{
	guard(UWiiClient::StaticConstructor);
	new(GetClass(),TEXT("UseVSync"),RF_Public)UBoolProperty(CPP_PROPERTY(UseVSync),TEXT("Video"),CPF_Config);
	new(GetClass(),TEXT("SafeArea"),RF_Public)UIntProperty(CPP_PROPERTY(SafeArea),TEXT("Video"),CPF_Config);
	// Defaults go on the class default object: a C++ constructor would overwrite the ini values.
	UseVSync = FIRST_BITFIELD;
	SafeArea = 0;
	unguard;
}

UWiiClient::UWiiClient()
{
	FullscreenViewport = NULL;
	FullscreenViewportX = WindowedViewportX = WiiVideoGetLogicalWidth();
	FullscreenViewportY = WindowedViewportY = WiiVideoGetLogicalHeight();
	FullscreenColorBits = WindowedColorBits = 16;
}

void UWiiClient::Destroy()
{
	guard(UWiiClient::Destroy);
	FullscreenViewport = NULL;
	UClient::Destroy();
	unguard;
}

void UWiiClient::Init( UEngine* InEngine )
{
	guard(UWiiClient::Init);
	UClient::Init( InEngine );
	SafeArea = Clamp( SafeArea, 0, 10 );
	WiiVideoSetSafeArea( SafeArea );
	FullscreenViewportX = WindowedViewportX = WiiVideoGetLogicalWidth();
	FullscreenViewportY = WindowedViewportY = WiiVideoGetLogicalHeight();
	FullscreenColorBits = WindowedColorBits = 16;
	debugf( TEXT("%s"), appFromAnsi(WiiVideoGetStatusLine((UseVSync & FIRST_BITFIELD)!=0,SafeArea)) );
	unguard;
}

void UWiiClient::ShowViewportWindows( DWORD ShowFlags, int DoShow )
{
	guard(UWiiClient::ShowViewportWindows);
	unguard;
}

void UWiiClient::EnableViewportWindows( DWORD ShowFlags, int DoEnable )
{
	guard(UWiiClient::EnableViewportWindows);
	unguard;
}

void UWiiClient::Tick()
{
	guard(UWiiClient::Tick);
	for( INT i=0; i<Viewports.Num(); ++i )
	{
		UWiiViewport* Viewport = CastChecked<UWiiViewport>( Viewports(i) );
		if( Viewport->IsRealtime() && Viewport->SizeX && Viewport->SizeY && Viewport->HoldCount==0 )
			Viewport->Repaint( 1 );
	}
	unguard;
}

UBOOL UWiiClient::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UWiiClient::Exec);
#ifdef WII_PROFILE
	if( ParseCommand(&Cmd,TEXT("PROF")) )
	{
		WiiProfilePrintCurrentWindow();
		return 1;
	}
#endif
	if( ParseCommand(&Cmd,TEXT("VSYNC")) )
	{
		UseVSync = (UseVSync & FIRST_BITFIELD) ? 0 : FIRST_BITFIELD;
		SaveConfig();
		Ar.Logf( TEXT("VSync %s"), (UseVSync & FIRST_BITFIELD) ? TEXT("on") : TEXT("off") );
		return 1;
	}
	return UClient::Exec( Cmd, Ar );
	unguard;
}

UViewport* UWiiClient::NewViewport( const FName Name )
{
	guard(UWiiClient::NewViewport);
	return new( this, Name )UWiiViewport( NULL, this );
	unguard;
}

void UWiiClient::MakeCurrent( UViewport* InViewport )
{
	guard(UWiiClient::MakeCurrent);
	FullscreenViewport = InViewport;
	for( INT i=0; i<Viewports.Num(); ++i )
		Viewports(i)->Current = Viewports(i)==InViewport;
	unguard;
}

void UWiiClient::Poll()
{
	guard(UWiiClient::Poll);
	unguard;
}

UViewport* UWiiClient::CurrentViewport()
{
	guard(UWiiClient::CurrentViewport);
	for( INT i=0; i<Viewports.Num(); ++i )
		if( Viewports(i)->Current )
			return Viewports(i);
	return Viewports.Num() ? Viewports(0) : NULL;
	unguard;
}

void UWiiClient::TryRenderDevice( UWiiViewport* Viewport, const TCHAR* ClassName )
{
	guard(UWiiClient::TryRenderDevice);
	if( Viewport->RenDev )
	{
		Viewport->RenDev->Exit();
		delete Viewport->RenDev;
		Viewport->RenDev = NULL;
	}

	UClass* RenderClass = UObject::StaticLoadClass(
		URenderDevice::StaticClass(), NULL, ClassName, NULL, LOAD_NoWarn, NULL );
	if( !RenderClass )
		return;

	URenderDevice* Device = ConstructObject<URenderDevice>( RenderClass );
	if( Device->Init( Viewport, WiiVideoGetLogicalWidth(), WiiVideoGetLogicalHeight(), 2, 1 ) )
		Viewport->RenDev = Device;
	else
	{
		Device->Exit();
		delete Device;
	}
	unguard;
}

UWiiViewport::UWiiViewport( ULevel* InLevel, UWiiClient* InClient )
: UViewport()
, Client( InClient )
{
	guard(UWiiViewport::UWiiViewport);
	SizeX = WiiVideoGetLogicalWidth();
	SizeY = WiiVideoGetLogicalHeight();
	ColorBytes = 2;
	Caps = 0;
	HoldCount = 0;
	unguard;
}

void UWiiViewport::Destroy()
{
	guard(UWiiViewport::Destroy);
	if( Client && Client->FullscreenViewport==this )
		Client->FullscreenViewport = NULL;
	UViewport::Destroy();
	unguard;
}

UBOOL UWiiViewport::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UWiiViewport::Lock);
	WiiVideoBeginFrame( ScreenClear.X, ScreenClear.Y, ScreenClear.Z );
	return UViewport::Lock( FlashScale, FlashFog, ScreenClear, RenderLockFlags, HitData, HitSize );
	unguard;
}

void UWiiViewport::Unlock( UBOOL Blit )
{
	guard(UWiiViewport::Unlock);
	UViewport::Unlock( Blit );
	if( Blit )
		WiiVideoPresent( (Client->UseVSync & FIRST_BITFIELD) != 0 );
	unguard;
}

UBOOL UWiiViewport::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UWiiViewport::Exec);
	if( UViewport::Exec(Cmd,Ar) )
		return 1;
	if( ParseCommand(&Cmd,TEXT("GetRes")) )
	{
		Ar.Logf( TEXT("%ix%i"), WiiVideoGetLogicalWidth(), WiiVideoGetLogicalHeight() );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentRes")) )
	{
		Ar.Logf( TEXT("%ix%i"), SizeX, SizeY );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SetRes")) )
		return 1;
	else if( ParseCommand(&Cmd,TEXT("GetColorDepths")) )
	{
		Ar.Log( TEXT("16") );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentColorDepth")) )
	{
		Ar.Log( TEXT("16") );
		return 1;
	}
	return 0;
	unguard;
}

void UWiiViewport::Repaint( UBOOL Blit )
{
	guard(UWiiViewport::Repaint);
	if( Client && Client->Engine && HoldCount==0 && RenDev && SizeX && SizeY )
		Client->Engine->Draw( this, Blit );
	unguard;
}

void UWiiViewport::SetModeCursor()
{
	guard(UWiiViewport::SetModeCursor);
	unguard;
}

void UWiiViewport::UpdateWindowFrame()
{
	guard(UWiiViewport::UpdateWindowFrame);
	unguard;
}

void UWiiViewport::OpenWindow( DWORD ParentWindow, UBOOL Temporary, INT NewX, INT NewY, INT OpenX, INT OpenY )
{
	guard(UWiiViewport::OpenWindow);

	SizeX = WiiVideoGetLogicalWidth();
	SizeY = WiiVideoGetLogicalHeight();
	ColorBytes = 2;
	if( !WiiVideoStart() )
		appErrorf( TEXT("Wii video GX initialization failed.") );
	Client->MakeCurrent( this );
	if( Actor )
		Actor->ShowFlags |= SHOW_RealTime;

	Client->TryRenderDevice( this, TEXT("ini:Engine.Engine.GameRenderDevice") );
	if( !RenDev )
		Client->TryRenderDevice( this, TEXT("ini:Engine.Engine.WindowedRenderDevice") );
	if( !RenDev )
		Client->TryRenderDevice( this, TEXT("WiiDrv.NullRenderDevice") );
	check(RenDev);
	unguard;
}

void UWiiViewport::CloseWindow()
{
	guard(UWiiViewport::CloseWindow);
	unguard;
}

void UWiiViewport::UpdateInput( UBOOL Reset )
{
	guard(UWiiViewport::UpdateInput);
	WiiInputUpdate( Client ? Client->Engine : NULL, this, Reset );
	unguard;
}

void* UWiiViewport::GetWindow()
{
	return this;
}

void UWiiViewport::SetMouseCapture( UBOOL Capture, UBOOL Clip, UBOOL FocusOnly )
{
	guard(UWiiViewport::SetMouseCapture);
	unguard;
}

UBOOL UWiiViewport::IsFullscreen()
{
	guard(UWiiViewport::IsFullscreen);
	return 1;
	unguard;
}

UBOOL UWiiViewport::ResizeViewport( DWORD BlitType, INT X, INT Y, INT InColorBytes )
{
	guard(UWiiViewport::ResizeViewport);
	if( RenDev && !RenDev->SetRes(WiiVideoGetLogicalWidth(),WiiVideoGetLogicalHeight(),2,1) )
		return 0;
	SizeX = WiiVideoGetLogicalWidth();
	SizeY = WiiVideoGetLogicalHeight();
	ColorBytes = 2;
	return 1;
	unguard;
}

UNullRenderDevice::UNullRenderDevice()
: Width(0)
, Height(0)
, ComplexSurfaceCalls(0)
, GouraudPolygonCalls(0)
, TileCalls(0)
, Locked(0)
{
	// Nothing samples the textures, so their mips stay on disk.
	PrefersDeferredLoad = 1;
}

UBOOL UNullRenderDevice::Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UNullRenderDevice::Init);
	Viewport = InViewport;
	Width = NewX;
	Height = NewY;
	Locked = 0;
	return 1;
	unguard;
}

UBOOL UNullRenderDevice::SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UNullRenderDevice::SetRes);
	Width = NewX;
	Height = NewY;
	return 1;
	unguard;
}

void UNullRenderDevice::Exit()
{
	guard(UNullRenderDevice::Exit);
	Locked = 0;
	Viewport = NULL;
	unguard;
}

void UNullRenderDevice::Flush( UBOOL AllowPrecache )
{
	guard(UNullRenderDevice::Flush);
	unguard;
}

UBOOL UNullRenderDevice::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UNullRenderDevice::Exec);
	return URenderDevice::Exec( Cmd, Ar );
	unguard;
}

void UNullRenderDevice::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UNullRenderDevice::Lock);
	Locked = 1;
	unguard;
}

void UNullRenderDevice::Unlock( UBOOL Blit )
{
	guard(UNullRenderDevice::Unlock);
	Locked = 0;
	unguard;
}

void UNullRenderDevice::DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )
{
	guard(UNullRenderDevice::DrawComplexSurface);
	++ComplexSurfaceCalls;
	unguard;
}

void UNullRenderDevice::DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span )
{
	guard(UNullRenderDevice::DrawGouraudPolygon);
	++GouraudPolygonCalls;
	unguard;
}

void UNullRenderDevice::DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags )
{
	guard(UNullRenderDevice::DrawTile);
	++TileCalls;
	unguard;
}

void UNullRenderDevice::Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 )
{
	guard(UNullRenderDevice::Draw2DLine);
	unguard;
}

void UNullRenderDevice::Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z )
{
	guard(UNullRenderDevice::Draw2DPoint);
	unguard;
}

void UNullRenderDevice::ClearZ( FSceneNode* Frame )
{
	guard(UNullRenderDevice::ClearZ);
	unguard;
}

void UNullRenderDevice::PushHit( const BYTE* Data, INT Count )
{
	guard(UNullRenderDevice::PushHit);
	unguard;
}

void UNullRenderDevice::PopHit( INT Count, UBOOL bForce )
{
	guard(UNullRenderDevice::PopHit);
	unguard;
}

void UNullRenderDevice::GetStats( TCHAR* Result )
{
	guard(UNullRenderDevice::GetStats);
	if( Result )
		appStrcpy( Result, TEXT("Null render device") );
	unguard;
}

void UNullRenderDevice::ReadPixels( FColor* Pixels )
{
	guard(UNullRenderDevice::ReadPixels);
	if( Pixels )
		appMemset( Pixels, 0, Max(Width,0) * Max(Height,0) * sizeof(FColor) );
	unguard;
}

void UNullRenderDevice::GetDrawCallCounts( INT& OutComplexSurfaces, INT& OutGouraudPolygons, INT& OutTiles ) const
{
	OutComplexSurfaces = ComplexSurfaceCalls;
	OutGouraudPolygons = GouraudPolygonCalls;
	OutTiles = TileCalls;
}

UNullAudioSubsystem::UNullAudioSubsystem()
: Viewport(NULL)
, Initialized(0)
{}

void UNullAudioSubsystem::Destroy()
{
	guard(UNullAudioSubsystem::Destroy);
	if( USound::Audio==this )
		USound::Audio = NULL;
	if( UMusic::Audio==this )
		UMusic::Audio = NULL;
	Viewport = NULL;
	Initialized = 0;
	Super::Destroy();
	unguard;
}

void UNullAudioSubsystem::ShutdownAfterError()
{
	guard(UNullAudioSubsystem::ShutdownAfterError);
	if( USound::Audio==this )
		USound::Audio = NULL;
	if( UMusic::Audio==this )
		UMusic::Audio = NULL;
	Viewport = NULL;
	Initialized = 0;
	Super::ShutdownAfterError();
	unguard;
}

UBOOL UNullAudioSubsystem::Init()
{
	guard(UNullAudioSubsystem::Init);
	Viewport = NULL;
	USound::Audio = this;
	UMusic::Audio = this;
	Initialized = 1;
	return 1;
	unguard;
}

void UNullAudioSubsystem::SetViewport( UViewport* InViewport )
{
	guard(UNullAudioSubsystem::SetViewport);
	Viewport = InViewport;
	unguard;
}

UBOOL UNullAudioSubsystem::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UNullAudioSubsystem::Exec);
	return 0;
	unguard;
}

void UNullAudioSubsystem::Update( FPointRegion Region, FCoords& Listener )
{
	guard(UNullAudioSubsystem::Update);
	unguard;
}

void UNullAudioSubsystem::RegisterMusic( UMusic* Music )
{
	guard(UNullAudioSubsystem::RegisterMusic);
	if( Music )
		Music->Data.Unload();
	unguard;
}

void UNullAudioSubsystem::RegisterSound( USound* Sound )
{
	guard(UNullAudioSubsystem::RegisterSound);
	if( Sound )
		Sound->Data.Unload();
	unguard;
}

void UNullAudioSubsystem::UnregisterSound( USound* Sound )
{
	guard(UNullAudioSubsystem::UnregisterSound);
	if( Sound )
		Sound->Data.Unload();
	unguard;
}

void UNullAudioSubsystem::UnregisterMusic( UMusic* Music )
{
	guard(UNullAudioSubsystem::UnregisterMusic);
	if( Music )
		Music->Data.Unload();
	unguard;
}

UBOOL UNullAudioSubsystem::PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch )
{
	guard(UNullAudioSubsystem::PlaySound);
	return 0;
	unguard;
}

void UNullAudioSubsystem::NoteDestroy( AActor* Actor )
{
	guard(UNullAudioSubsystem::NoteDestroy);
	unguard;
}

UBOOL UNullAudioSubsystem::GetLowQualitySetting()
{
	guard(UNullAudioSubsystem::GetLowQualitySetting);
	return 0;
	unguard;
}

UViewport* UNullAudioSubsystem::GetViewport()
{
	guard(UNullAudioSubsystem::GetViewport);
	return Viewport;
	unguard;
}

void UNullAudioSubsystem::RenderAudioGeometry( FSceneNode* Frame )
{
	guard(UNullAudioSubsystem::RenderAudioGeometry);
	unguard;
}

void UNullAudioSubsystem::PostRender( FSceneNode* Frame )
{
	guard(UNullAudioSubsystem::PostRender);
	unguard;
}
