#include "GXDrv.h"

#include <gccore.h>

IMPLEMENT_PACKAGE(GXDrv);
IMPLEMENT_CLASS(UGXRenderDevice);

#ifdef PLATFORM_WII
UGXRenderDevice::FWiiDynamicTextureEntry UGXRenderDevice::WiiDynamicTextures[64];
INT UGXRenderDevice::WiiDynamicTextureHead = 0;
INT UGXRenderDevice::WiiDynamicTextureCount = 0;
#ifdef WII_PROFILE
INT UGXRenderDevice::WiiDynamicTexturesQueued = 0;
INT UGXRenderDevice::WiiDynamicTexturesDone = 0;
INT UGXRenderDevice::WiiDynamicTexturesInvalid = 0;
INT UGXRenderDevice::WiiDynamicTexturesDropped = 0;
#endif

void UGXRenderDevice::QueueDynamicTexture( UObject* Object )
{
	UTexture* Tex = Cast<UTexture>( Object );
	if( !Tex || Tex->bParametric )
		return;
	for( INT i=0; i<WiiDynamicTextureCount; ++i )
		if( WiiDynamicTextures[(WiiDynamicTextureHead+i)&63].Texture==Tex )
			return;
	if( WiiDynamicTextureCount==64 )
	{
#ifdef WII_PROFILE
		++WiiDynamicTexturesDropped;
#endif
		return;
	}
	INT Slot = (WiiDynamicTextureHead+WiiDynamicTextureCount)&63;
	WiiDynamicTextures[Slot].Index = (INT)Tex->GetIndex();
	WiiDynamicTextures[Slot].Texture = Tex;
	++WiiDynamicTextureCount;
#ifdef WII_PROFILE
	++WiiDynamicTexturesQueued;
#endif
}
#endif

static void GXDrvFlushPendingBatch( void* Context )
{
	((UGXRenderDevice*)Context)->FlushBatch();
}

static UBOOL GXDrvIsPawnSkin( UTexture* Texture, void* Context )
{
	UViewport* Viewport = ((UGXRenderDevice*)Context)->Viewport;
	ALevelInfo* LevelInfo = Viewport && Viewport->Actor ? Viewport->Actor->Level : NULL;
	for( APawn* P=LevelInfo ? LevelInfo->PawnList : NULL; P; P=P->nextPawn )
	{
		if( P->Skin==Texture )
			return 1;
		for( INT k=0; k<ARRAY_COUNT(P->MultiSkins); k++ )
			if( P->MultiSkins[k]==Texture )
				return 1;
	}
	return 0;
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
#ifdef PLATFORM_WII
, PrecacheSourceBytes(0)
#endif
{}

UBOOL UGXRenderDevice::Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UGXRenderDevice::Init);
	InvalidateGouraudState();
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
	TextureCache.SetKeepSourceCallback( GXDrvIsPawnSkin, this );
	if( !TextureCache.Init() )
	{
		debugf( NAME_Warning, TEXT("GXDrv: could not initialize the 16 MB texture cache") );
		return 0;
	}
#ifdef PLATFORM_WII
	WiiDynamicTextureHead = 0;
	WiiDynamicTextureCount = 0;
#ifdef WII_PROFILE
	WiiDynamicTexturesQueued = 0;
	WiiDynamicTexturesDone = 0;
	WiiDynamicTexturesInvalid = 0;
	WiiDynamicTexturesDropped = 0;
#endif
	GWiiDynamicLoadNotify = QueueDynamicTexture;
#endif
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
	InvalidateGouraudState();
#ifdef WII_PROFILE
	TCHAR Line[512];
	TextureCache.GetStatsLine( Line );
	debugf( TEXT("PROFTEXCACHE %s"), Line );
#ifdef PLATFORM_WII
	debugf( TEXT("PROFSCRIPTTEX queued=%i done=%i invalid=%i dropped=%i"), WiiDynamicTexturesQueued, WiiDynamicTexturesDone, WiiDynamicTexturesInvalid, WiiDynamicTexturesDropped );
#endif
#endif
#ifdef PLATFORM_WII
	if( GWiiDynamicLoadNotify==QueueDynamicTexture )
		GWiiDynamicLoadNotify = NULL;
	ReleasePrecacheSources();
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
	InvalidateGouraudState();
#ifdef PLATFORM_WII
	ReleasePrecacheSources();
#endif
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
