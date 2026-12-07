#ifndef _INC_WIIDRV
#define _INC_WIIDRV

#include "Engine.h"
#include "UnRender.h"

class FOutputDeviceFile;

#ifdef WIIDRV_EXPORTS
#define WIIDRV_API DLL_EXPORT
#else
#define WIIDRV_API DLL_IMPORT
#endif

WIIDRV_API UBOOL WiiDrvInit( INT Argc, char** Argv );
WIIDRV_API UBOOL WiiDrvPrepareInis();
WIIDRV_API const char* WiiDrvDataRoot();
WIIDRV_API void WiiDrvPump();
WIIDRV_API DWORD WiiDrvGetPadMask();
WIIDRV_API void WiiDrvUnmount();
WIIDRV_API void WiiDrvShutdown( FOutputDeviceFile* LogFile );
WIIDRV_API void WiiDrvLatchPower();
WIIDRV_API void WiiDrvLatchReset();
WIIDRV_API void WiiDrvLatchHome();
WIIDRV_API void WiiDrvDiscReadStats( DWORD& Calls, DWORD& Sectors, FLOAT& Ms );

#ifdef UT99WII_DRV_TEST
WIIDRV_API void WiiDrvClearLatchesForTest();
#endif

#if defined(UT99WII_INPUT_TEST) || defined(UT99WII_NET_TEST)
struct FWiiRawPads;
WIIDRV_API void WiiInputSetTestOverride( FWiiRawPads* Raw );
#endif

class UWiiClient;

class WIIDRV_API UWiiViewport : public UViewport
{
	DECLARE_CLASS( UWiiViewport, UViewport, CLASS_Transient )
	NO_DEFAULT_CONSTRUCTOR( UWiiViewport )
	friend class UWiiClient;

public:
	UWiiViewport( ULevel* InLevel, UWiiClient* InClient );

	virtual void Destroy();
	virtual UBOOL Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData=NULL, INT* HitSize=NULL );
	virtual void Unlock( UBOOL Blit=0 );
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	virtual void Repaint( UBOOL Blit );
	virtual void SetModeCursor();
	virtual void UpdateWindowFrame();
	virtual void OpenWindow( DWORD ParentWindow, UBOOL Temporary, INT NewX, INT NewY, INT OpenX, INT OpenY );
	virtual void CloseWindow();
	virtual void UpdateInput( UBOOL Reset );
	virtual void* GetWindow();
	virtual void SetMouseCapture( UBOOL Capture, UBOOL Clip, UBOOL FocusOnly=0 );
	virtual UBOOL IsFullscreen();
	virtual UBOOL ResizeViewport( DWORD BlitType, INT X=INDEX_NONE, INT Y=INDEX_NONE, INT ColorBytes=INDEX_NONE );

private:
	UWiiClient* Client;
	INT HoldCount;
};

class WIIDRV_API UWiiClient : public UClient
{
	DECLARE_CLASS( UWiiClient, UClient, CLASS_Transient|CLASS_Config )
	friend class UWiiViewport;

public:
	UWiiClient();

	virtual void Destroy();
	virtual void Init( UEngine* InEngine );
	virtual void ShowViewportWindows( DWORD ShowFlags, int DoShow );
	virtual void EnableViewportWindows( DWORD ShowFlags, int DoEnable );
	virtual void Tick();
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	virtual UViewport* NewViewport( const FName Name );
	virtual void MakeCurrent( UViewport* InViewport );
	virtual void Poll();
	virtual UViewport* CurrentViewport();
	void StaticConstructor();

	void TryRenderDevice( UWiiViewport* Viewport, const TCHAR* ClassName );

private:
	BITFIELD UseVSync;
	INT SafeArea;
	UViewport* FullscreenViewport;
};

class WIIDRV_API UNullRenderDevice : public URenderDevice
{
	DECLARE_CLASS( UNullRenderDevice, URenderDevice, CLASS_Config )

public:
	UNullRenderDevice();

	virtual UBOOL Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	virtual UBOOL SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	virtual void Exit();
	virtual void Flush( UBOOL AllowPrecache );
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
	virtual void Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize );
	virtual void Unlock( UBOOL Blit );
	virtual void DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet );
	virtual void DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span );
	virtual void DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags );
	virtual void Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 );
	virtual void Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z );
	virtual void ClearZ( FSceneNode* Frame );
	virtual void PushHit( const BYTE* Data, INT Count );
	virtual void PopHit( INT Count, UBOOL bForce );
	virtual void GetStats( TCHAR* Result );
	virtual void ReadPixels( FColor* Pixels );

	void GetDrawCallCounts( INT& ComplexSurfaces, INT& GouraudPolygons, INT& Tiles ) const;

private:
	INT Width;
	INT Height;
	INT ComplexSurfaceCalls;
	INT GouraudPolygonCalls;
	INT TileCalls;
	UBOOL Locked;
};

class WIIDRV_API UNullAudioSubsystem : public UAudioSubsystem
{
	DECLARE_CLASS( UNullAudioSubsystem, UAudioSubsystem, CLASS_Config )

public:
	UNullAudioSubsystem();

	virtual void Destroy();
	virtual void ShutdownAfterError();
	virtual UBOOL Init();
	virtual void SetViewport( UViewport* InViewport );
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	virtual void Update( FPointRegion Region, FCoords& Listener );
	virtual void RegisterMusic( UMusic* Music );
	virtual void RegisterSound( USound* Sound );
	virtual void UnregisterSound( USound* Sound );
	virtual void UnregisterMusic( UMusic* Music );
	virtual UBOOL PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch );
	virtual void NoteDestroy( AActor* Actor );
	virtual UBOOL GetLowQualitySetting();
	virtual UViewport* GetViewport();
	virtual void RenderAudioGeometry( FSceneNode* Frame );
	virtual void PostRender( FSceneNode* Frame );

private:
	UViewport* Viewport;
	UBOOL Initialized;
};

#endif
