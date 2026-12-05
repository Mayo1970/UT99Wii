#include "GXDrv.h"

#include <gccore.h>

IMPLEMENT_PACKAGE(GXDrv);
IMPLEMENT_CLASS(UGXRenderDevice);

static void GXDrvFlushPendingBatch( void* Context )
{
	((UGXRenderDevice*)Context)->FlushBatch();
}

void UGXRenderDevice::StaticConstructor()
{
	guard(UGXRenderDevice::StaticConstructor);
	// Config defaults: a C++ constructor would overwrite the ini values.
	VolumetricLighting = ShinySurfaces = Coronas = HighDetailActors = DetailTextures = FIRST_BITFIELD;
	UsePrecache = FIRST_BITFIELD;
	new(GetClass(),TEXT("UsePrecache"),RF_Public)UBoolProperty(CPP_PROPERTY(UsePrecache),TEXT("Options"),CPF_Config);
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
, NeedsClear(0)
{}

UBOOL UGXRenderDevice::Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UGXRenderDevice::Init);
	Viewport = InViewport;
	Width = NewX;
	Height = NewY;
	Locked = 0;
	PendingPresent = 0;
	NeedsClear = 0;
	// The startup map loads before the viewport exists, so its LoadMap Flush(1) never reaches this device.
	PrecacheOnFlip = UsePrecache!=0 && !GIsEditor;
	SupportsFogMaps = 1;
	SupportsDistanceFog = 1;
	PrefersDeferredLoad = 1;
	SupportsTC = 0;
	TextureCache.SetFlushCallback( GXDrvFlushPendingBatch, this );
	if( !TextureCache.Init() )
	{
		debugf( NAME_Warning, TEXT("GXDrv: could not initialize the 16 MB texture cache") );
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
#ifdef WII_PROFILE
	TCHAR Line[512];
	TextureCache.GetStatsLine( Line );
	debugf( TEXT("PROFTEXCACHE %s"), Line );
#endif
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
	if( AllowPrecache && UsePrecache && !GIsEditor )
		PrecacheOnFlip = 1;
	unguard;
}

UBOOL UGXRenderDevice::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UGXRenderDevice::Exec);
	if( ParseCommand(&Cmd,TEXT("GXTEX")) )
	{
		TCHAR Line[512];
		TextureCache.GetStatsLine( Line );
		Ar.Logf( TEXT("%s"), Line );
		return 1;
	}
	return URenderDevice::Exec( Cmd, Ar );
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
