#include "GXDrv.h"

#include <gccore.h>

IMPLEMENT_PACKAGE(GXDrv);
IMPLEMENT_CLASS(UGXRenderDevice);

void UGXRenderDevice::StaticConstructor()
{
	guard(UGXRenderDevice::StaticConstructor);
	// Config defaults: a C++ constructor would overwrite the ini values.
	VolumetricLighting = ShinySurfaces = Coronas = HighDetailActors = DetailTextures = FIRST_BITFIELD;
	unguard;
}

UGXRenderDevice::UGXRenderDevice()
: Width(0)
, Height(0)
, ComplexSurfaceCalls(0)
, GouraudPolygonCalls(0)
, TileCalls(0)
, Locked(0)
, PendingPresent(0)
{}

UBOOL UGXRenderDevice::Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UGXRenderDevice::Init);
	Viewport = InViewport;
	Width = NewX;
	Height = NewY;
	Locked = 0;
	PendingPresent = 0;
	SupportsFogMaps = 1;
	SupportsDistanceFog = 1;
	PrefersDeferredLoad = 1;
	SupportsTC = 0;
	if( !TextureCache.Init() )
	{
		debugf( NAME_Warning, TEXT("GXDrv: could not initialize the 12 MB texture cache") );
		return 0;
	}
	return 1;
	unguard;
}

UBOOL UGXRenderDevice::SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UGXRenderDevice::SetRes);
	Width = NewX;
	Height = NewY;
	return 1;
	unguard;
}

void UGXRenderDevice::Exit()
{
	guard(UGXRenderDevice::Exit);
	TextureCache.Flush();
	Locked = 0;
	PendingPresent = 0;
	Viewport = NULL;
	unguard;
}

void UGXRenderDevice::Flush( UBOOL AllowPrecache )
{
	guard(UGXRenderDevice::Flush);
	TextureCache.Flush();
	unguard;
}

UBOOL UGXRenderDevice::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UGXRenderDevice::Exec);
	if( ParseCommand(&Cmd,TEXT("GXTEX")) )
	{
		TCHAR Line[256];
		TextureCache.GetStatsLine( Line );
		Ar.Logf( TEXT("%s"), Line );
		return 1;
	}
	return URenderDevice::Exec( Cmd, Ar );
	unguard;
}

void UGXRenderDevice::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UGXRenderDevice::Lock);
	if( PendingPresent )
		TextureCache.EndFrame();
	PendingPresent = 0;
	Locked = 1;
	unguard;
}

void UGXRenderDevice::Unlock( UBOOL Blit )
{
	guard(UGXRenderDevice::Unlock);
	Locked = 0;
	PendingPresent = Blit;
	unguard;
}

void UGXRenderDevice::DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )
{
	guard(UGXRenderDevice::DrawComplexSurface);
	++ComplexSurfaceCalls;
	TextureCache.BeginDraw();
	DWORD BaseFlags = Surface.PolyFlags & (PF_Masked|PF_NoSmooth);
	DWORD OtherFlags = Surface.PolyFlags & PF_NoSmooth;
	if( Surface.Texture )
		TextureCache.Bind( 0, *Surface.Texture, BaseFlags );
	if( Surface.LightMap )
		TextureCache.Bind( 1, *Surface.LightMap, OtherFlags );
	if( Surface.MacroTexture )
		TextureCache.Bind( 2, *Surface.MacroTexture, OtherFlags );
	if( Surface.FogMap )
		TextureCache.Bind( 3, *Surface.FogMap, OtherFlags );
	if( Surface.DetailTexture && DetailTextures )
		TextureCache.Bind( 4, *Surface.DetailTexture, OtherFlags );
	unguard;
}

void UGXRenderDevice::DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span )
{
	guard(UGXRenderDevice::DrawGouraudPolygon);
	++GouraudPolygonCalls;
	TextureCache.BeginDraw();
	TextureCache.Bind( 0, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
	unguard;
}

void UGXRenderDevice::DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags )
{
	guard(UGXRenderDevice::DrawTile);
	++TileCalls;
	TextureCache.BeginDraw();
	TextureCache.Bind( 0, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
	unguard;
}

void UGXRenderDevice::Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 )
{
	guard(UGXRenderDevice::Draw2DLine);
	unguard;
}

void UGXRenderDevice::Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z )
{
	guard(UGXRenderDevice::Draw2DPoint);
	unguard;
}

void UGXRenderDevice::ClearZ( FSceneNode* Frame )
{
	guard(UGXRenderDevice::ClearZ);
	unguard;
}

void UGXRenderDevice::PushHit( const BYTE* Data, INT Count )
{
	guard(UGXRenderDevice::PushHit);
	unguard;
}

void UGXRenderDevice::PopHit( INT Count, UBOOL bForce )
{
	guard(UGXRenderDevice::PopHit);
	unguard;
}

void UGXRenderDevice::GetStats( TCHAR* Result )
{
	guard(UGXRenderDevice::GetStats);
	TextureCache.GetStatsLine( Result );
	unguard;
}

void UGXRenderDevice::ReadPixels( FColor* Pixels )
{
	guard(UGXRenderDevice::ReadPixels);
	if( Pixels )
		appMemset( Pixels, 0, Max(Width,0) * Max(Height,0) * sizeof(FColor) );
	unguard;
}

void UGXRenderDevice::PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags )
{
	guard(UGXRenderDevice::PrecacheTexture);
	TextureCache.BeginDraw();
	TextureCache.Bind( 0, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
	unguard;
}

void UGXRenderDevice::GetDrawCallCounts( INT& OutComplexSurfaces, INT& OutGouraudPolygons, INT& OutTiles ) const
{
	OutComplexSurfaces = ComplexSurfaceCalls;
	OutGouraudPolygons = GouraudPolygonCalls;
	OutTiles = TileCalls;
}

void UGXRenderDevice::GetTextureCacheStats( FGXTextureCacheStats& OutStats ) const
{
	TextureCache.GetStats( OutStats );
}

void UGXRenderDevice::GetTextureCacheStatsLine( TCHAR* Result ) const
{
	TextureCache.GetStatsLine( Result );
}
