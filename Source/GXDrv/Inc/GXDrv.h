#ifndef _INC_GXDRV
#define _INC_GXDRV

#include "WiiDrv.h"
#include "GXTextureCache.h"

#ifdef GXDRV_EXPORTS
#define GXDRV_API DLL_EXPORT
#else
#define GXDRV_API DLL_IMPORT
#endif

class GXDRV_API UGXRenderDevice : public URenderDevice
{
	DECLARE_CLASS( UGXRenderDevice, URenderDevice, CLASS_Config )

public:
	UGXRenderDevice();
	void StaticConstructor();
	virtual UBOOL Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	virtual UBOOL SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	virtual void Exit();
	virtual void Flush( UBOOL AllowPrecache );
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
	virtual void Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize );
	virtual void Unlock( UBOOL Blit );
	virtual void EndFlash();
	virtual void SetSceneNode( FSceneNode* Frame );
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
	virtual void PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags );
	void FlushBatch();
	void InvalidateGouraudState();
	void GetDrawCallCounts( INT& ComplexSurfaces, INT& GouraudPolygons, INT& Tiles ) const;
	void GetTextureCacheStats( FGXTextureCacheStats& OutStats ) const;
	void GetTextureCacheStatsLine( TCHAR* Result ) const;

private:
#ifdef PLATFORM_WII
	struct FWiiDynamicTextureEntry
	{
		INT Index;
		UTexture* Texture;
	};
	static void QueueDynamicTexture( UObject* Object );
	void PrecacheSource( FTextureInfo& Info );
	void ReleasePrecacheSources();
	TArray<FWiiDynamicTextureEntry> PrecacheSources;
	INT PrecacheSourceBytes;
	static FWiiDynamicTextureEntry WiiDynamicTextures[64];
	static INT WiiDynamicTextureHead;
	static INT WiiDynamicTextureCount;
#ifdef WII_PROFILE
	static INT WiiDynamicTexturesQueued;
	static INT WiiDynamicTexturesDone;
	static INT WiiDynamicTexturesInvalid;
	static INT WiiDynamicTexturesDropped;
#endif
#endif
	BITFIELD UsePrecache;
	INT Width;
	INT Height;
	INT ComplexSurfaceCalls;
	INT GouraudPolygonCalls;
	INT TileCalls;
	UBOOL Locked;
	UBOOL PendingPresent;
	UBOOL NeedsClear;
	FGXTextureCache TextureCache;
};

#endif
