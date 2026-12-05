#include "Core.h"

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include "Engine.h"
#include "GXDrv.h"
#include "WiiVideo.h"

#define DRAW_TOLERANCE 10
#define DRAW_XFB_TOLERANCE 24

static UBOOL GDrawTestFailed = 0;
static QWORD GDrawTestNextID = 0x200000;
static FSceneNode GDrawTestFrame;

struct FDrawTestTexture
{
	FTextureInfo Info;
	FMipmapBase Mip;
	TArray<BYTE> Data;
	FColor Palette[256];
	INT BytesPerTexel;

	FDrawTestTexture( ETextureFormat Format, INT Width, INT Height, BYTE CacheBase=CID_RenderTexture )
	{
		appMemzero( &Info, sizeof(Info) );
		appMemzero( &Mip, sizeof(Mip) );
		BytesPerTexel = Format==TEXF_P8 ? 1 : 4;
		Info.CacheID = (GDrawTestNextID += 256) | CacheBase;
		Info.PaletteCacheID = GDrawTestNextID | CID_RenderPalette;
		Info.Format = Format;
		Info.UScale = Info.VScale = 1.f;
		Info.USize = Info.UClamp = Width;
		Info.VSize = Info.VClamp = Height;
		Info.NumMips = 1;
		Info.Mips[0] = &Mip;
		if( Format==TEXF_P8 )
			Info.Palette = Palette;
		for( INT i=0; i<256; ++i )
			Palette[i] = FColor( i, 255-i, (i*37)&255, 0 );
		Data.AddZeroed( Width*Height*BytesPerTexel );
		Mip.USize = Width;
		Mip.VSize = Height;
		Mip.DataPtr = &Data(0);
	}

	void SetIndex( INT X, INT Y, BYTE Index )
	{
		Data((Y*Info.USize+X)*BytesPerTexel) = Index;
	}

	void SetRGBA( INT X, INT Y, BYTE Red, BYTE Green, BYTE Blue, BYTE Alpha=255 )
	{
		BYTE* Pixel = &Data((Y*Info.USize+X)*BytesPerTexel);
		Pixel[0] = Blue;
		Pixel[1] = Green;
		Pixel[2] = Red;
		Pixel[3] = Alpha;
	}

	void SetRGBA7( INT X, INT Y, BYTE Red, BYTE Green, BYTE Blue, BYTE Alpha=127 )
	{
		BYTE* Pixel = &Data((Y*Info.USize+X)*BytesPerTexel);
		Pixel[0] = Blue;
		Pixel[1] = Green;
		Pixel[2] = Red;
		Pixel[3] = Alpha;
	}

	void FillIndex( BYTE Index )
	{
		for( INT i=0; i<Data.Num(); ++i )
			Data(i) = Index;
	}

	void FillRGBA( BYTE Red, BYTE Green, BYTE Blue, BYTE Alpha=255 )
	{
		for( INT Y=0; Y<Info.VSize; ++Y )
			for( INT X=0; X<Info.USize; ++X )
				SetRGBA( X, Y, Red, Green, Blue, Alpha );
		Info.bRealtimeChanged = 1;
	}

	void FillRGBA7( BYTE Red, BYTE Green, BYTE Blue, BYTE Alpha=127 )
	{
		for( INT Y=0; Y<Info.VSize; ++Y )
			for( INT X=0; X<Info.USize; ++X )
				SetRGBA7( X, Y, Red, Green, Blue, Alpha );
		Info.bRealtimeChanged = 1;
	}
};

union FDrawTestPolyStorage
{
	QWORD Alignment;
	BYTE Data[sizeof(FSavedPoly)+8*sizeof(FTransform*)];
};

static void DrawTestCheck( const char* Name, UBOOL Ok, const char* Detail="pixel mismatch" )
{
	printf( "UTW_DRAW %s %s%s\n", Name, Ok ? "ok" : "FAIL: ", Ok ? "" : Detail );
	if( !Ok )
		GDrawTestFailed = 1;
}

static void DrawTestSetupFrame()
{
	appMemzero( &GDrawTestFrame, sizeof(GDrawTestFrame) );
	GDrawTestFrame.X = WiiVideoGetLogicalWidth();
	GDrawTestFrame.Y = WiiVideoGetLogicalHeight();
	GDrawTestFrame.FX = (FLOAT)GDrawTestFrame.X;
	GDrawTestFrame.FY = (FLOAT)GDrawTestFrame.Y;
	GDrawTestFrame.FX2 = GDrawTestFrame.FX*0.5f;
	GDrawTestFrame.FY2 = GDrawTestFrame.FY*0.5f;
	GDrawTestFrame.Proj = FVector( 0.5f-0.5f*GDrawTestFrame.FX, 0.5f-0.5f*GDrawTestFrame.FY, GDrawTestFrame.FX*0.5f );
}

// Draws are batched until the next state change or Unlock, so a pixel check flushes first.
static void DrawTestSync( UGXRenderDevice& Device )
{
	Device.FlushBatch();
	GX_DrawDone();
}

static void DrawTestBegin( UGXRenderDevice& Device, FPlane Clear=FPlane(0.f,0.f,0.f,1.f) )
{
	Device.Lock( FPlane(0.5f,0.5f,0.5f,0.f), FPlane(0.f,0.f,0.f,0.f), Clear,
		LOCKR_ClearScreen, NULL, NULL );
	Device.SetSceneNode( &GDrawTestFrame );
}

static void DrawTestEnd( UGXRenderDevice& Device )
{
	DrawTestSync( Device );
	Device.Unlock( 0 );
}

static void DrawTestMapPixel( INT X, INT Y, INT& EfbX, INT& EfbY )
{
	INT SafeX, SafeY, SafeWidth, SafeHeight;
	WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
	EfbX = SafeX + (INT)(((QWORD)(2*X+1)*SafeWidth)/(2*Max(WiiVideoGetLogicalWidth(),1)));
	EfbY = SafeY + (INT)(((QWORD)(2*Y+1)*SafeHeight)/(2*Max(WiiVideoGetLogicalHeight(),1)));
	EfbX = Clamp<INT>( EfbX, SafeX, SafeX+SafeWidth-1 );
	EfbY = Clamp<INT>( EfbY, SafeY, SafeY+SafeHeight-1 );
}

static UBOOL DrawTestPixel( INT X, INT Y, INT Red, INT Green, INT Blue, INT Tolerance=DRAW_TOLERANCE )
{
	INT EfbX, EfbY;
	GXColor Actual;
	DrawTestMapPixel( X, Y, EfbX, EfbY );
	GX_PokeAlphaRead( GX_READ_NONE );
	GX_PeekARGB( EfbX, EfbY, &Actual );
	if( Abs((INT)Actual.r-Red)>Tolerance || Abs((INT)Actual.g-Green)>Tolerance || Abs((INT)Actual.b-Blue)>Tolerance )
	{
		printf( "UTW_DRAW pixel %d,%d got %d,%d,%d expected %d,%d,%d\n", X, Y,
			Actual.r, Actual.g, Actual.b, Red, Green, Blue );
		return 0;
	}
	return 1;
}

static UBOOL DrawTestReadPixel( const FColor& Pixel, INT Red, INT Green, INT Blue, INT Tolerance )
{
	return Abs((INT)Pixel.R-Blue)<=Tolerance && Abs((INT)Pixel.G-Green)<=Tolerance &&
		Abs((INT)Pixel.B-Red)<=Tolerance && Pixel.A==255;
}

static void DrawTestDrawTile( UGXRenderDevice& Device, FDrawTestTexture& Texture,
	FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT Z, DWORD Flags=PF_NoSmooth,
	FPlane Color=FPlane(1.f,1.f,1.f,1.f), FLOAT U=0.f, FLOAT V=0.f, FLOAT UL=1.f, FLOAT VL=1.f )
{
	Device.DrawTile( &GDrawTestFrame, Texture.Info, X, Y, XL, YL, U, V, UL, VL,
		NULL, Z, Color, FPlane(0.f,0.f,0.f,0.f), Flags );
}

static FVector DrawTestViewPoint( FLOAT X, FLOAT Y, FLOAT Z )
{
	FLOAT ScaleX = 2.f*Z/GDrawTestFrame.FX;
	FLOAT ScaleY = 2.f*Z/GDrawTestFrame.FX;
	return FVector( (X-GDrawTestFrame.FX2)*ScaleX, (Y-GDrawTestFrame.FY2)*ScaleY, Z );
}

static FSavedPoly* DrawTestMakePoly( FDrawTestPolyStorage& Storage, FTransform* Points[4], UBOOL Reverse=0 )
{
	appMemzero( Storage.Data, sizeof(Storage.Data) );
	FSavedPoly* Poly = (FSavedPoly*)Storage.Data;
	Poly->Next = NULL;
	Poly->NumPts = 4;
	for( INT i=0; i<4; ++i )
		Poly->Pts[i] = Points[Reverse ? 3-i : i];
	return Poly;
}

static void DrawTestMakeSurface( FSurfaceInfo& Surface, FSurfaceFacet& Facet, FDrawTestPolyStorage& Storage,
	FTransform Points[4], FDrawTestTexture& Base, FLOAT X0=160.f, FLOAT Y0=120.f, FLOAT X1=480.f, FLOAT Y1=360.f,
	FLOAT Z0=100.f, FLOAT Z1=100.f, UBOOL Reverse=0 )
{
	appMemzero( &Surface, sizeof(Surface) );
	appMemzero( &Facet, sizeof(Facet) );
	Surface.Texture = &Base.Info;
	Points[0].Point = DrawTestViewPoint( X0, Y0, Z0 );
	Points[1].Point = DrawTestViewPoint( X1, Y0, Z1 );
	Points[2].Point = DrawTestViewPoint( X1, Y1, Z1 );
	Points[3].Point = DrawTestViewPoint( X0, Y1, Z0 );
	FTransform* Refs[4] = { &Points[0], &Points[1], &Points[2], &Points[3] };
	FLOAT RangeX = Points[1].Point.X-Points[0].Point.X;
	FLOAT RangeY = Points[3].Point.Y-Points[0].Point.Y;
	FLOAT AxisX = Base.Info.UScale*Base.Info.USize/(RangeX!=0.f ? RangeX : 1.f);
	FLOAT AxisY = Base.Info.VScale*Base.Info.VSize/(RangeY!=0.f ? RangeY : 1.f);
	Facet.MapCoords = FCoords( FVector(0.f,0.f,0.f), FVector(AxisX,0.f,0.f), FVector(0.f,AxisY,0.f), FVector(0.f,0.f,1.f) );
	Facet.Polys = DrawTestMakePoly( Storage, Refs, Reverse );
}

static void DrawTestComplex( UGXRenderDevice& Device, FDrawTestTexture& Base, DWORD Flags=PF_NoSmooth,
	FDrawTestTexture* Light=NULL, FDrawTestTexture* Macro=NULL, FDrawTestTexture* Fog=NULL,
	FDrawTestTexture* Detail=NULL, FLOAT Z0=100.f, FLOAT Z1=100.f, UBOOL Reverse=0,
	FLOAT X0=160.f, FLOAT Y0=120.f, FLOAT X1=480.f, FLOAT Y1=360.f )
{
	FSurfaceInfo Surface;
	FSurfaceFacet Facet;
	FDrawTestPolyStorage Storage;
	FTransform Points[4];
	DrawTestMakeSurface( Surface, Facet, Storage, Points, Base, X0, Y0, X1, Y1, Z0, Z1, Reverse );
	Surface.PolyFlags = Flags;
	Surface.LightMap = Light ? &Light->Info : NULL;
	Surface.MacroTexture = Macro ? &Macro->Info : NULL;
	Surface.FogMap = Fog ? &Fog->Info : NULL;
	Surface.DetailTexture = Detail ? &Detail->Info : NULL;
	Device.DrawComplexSurface( &GDrawTestFrame, Surface, Facet );
}

static void DrawTestBackground( UGXRenderDevice& Device, FDrawTestTexture& Texture, FLOAT Z=300.f )
{
	DrawTestDrawTile( Device, Texture, 0.f, 0.f, (FLOAT)GDrawTestFrame.X, (FLOAT)GDrawTestFrame.Y,
		Z, PF_NoSmooth|PF_Occlude, FPlane(1.f,1.f,1.f,1.f), 0.f, 0.f, 1.f, 1.f );
}

static INT DrawTestExpand7( INT Value )
{
	return (Value<<1)|(Value>>6);
}

static UBOOL DrawTestBlendTile( UGXRenderDevice& Device, DWORD Flags, BYTE SrcR, BYTE SrcG, BYTE SrcB,
	BYTE SrcA, BYTE DstR, BYTE DstG, BYTE DstB, INT ExpR, INT ExpG, INT ExpB )
{
	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Front( TEXF_RGBA8, 1, 1 );
	Back.FillRGBA( DstR, DstG, DstB );
	Front.FillRGBA( SrcR, SrcG, SrcB, SrcA );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestDrawTile( Device, Front, 220.f, 150.f, 180.f, 140.f, 100.f, Flags,
		FPlane(1.f,1.f,1.f,1.f), 0.f, 0.f, 1.f, 1.f );
	DrawTestSync( Device );
	UBOOL Ok = DrawTestPixel( 300, 220, ExpR, ExpG, ExpB );
	DrawTestEnd( Device );
	return Ok;
}

static INT DrawTestClamp( INT Value )
{
	return Clamp<INT>( Value, 0, 255 );
}

static UBOOL DrawTestRunTilePosition( UGXRenderDevice& Device )
{
	FDrawTestTexture Tex( TEXF_RGBA8, 2, 2 );
	Tex.SetRGBA( 0, 0, 240, 20, 20 );
	Tex.SetRGBA( 1, 0, 20, 240, 20 );
	Tex.SetRGBA( 0, 1, 20, 20, 240 );
	Tex.SetRGBA( 1, 1, 240, 240, 240 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Tex, 80.f, 60.f, 160.f, 120.f, 100.f, PF_NoSmooth,
		FPlane(0.5f,0.5f,0.5f,1.f), 0.f, 0.f, 2.f, 2.f );
	DrawTestSync( Device );
	UBOOL Ok = DrawTestPixel( 100, 80, 120, 10, 10 ) && DrawTestPixel( 220, 80, 10, 120, 10 ) &&
		DrawTestPixel( 100, 160, 10, 10, 120 ) && DrawTestPixel( 220, 160, 120, 120, 120 );
	DrawTestEnd( Device );
	return Ok;
}

static UBOOL DrawTestRunMaskedTile( UGXRenderDevice& Device )
{
	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Mask( TEXF_P8, 2, 1 );
	Back.FillRGBA( 20, 40, 180 );
	Mask.Palette[1] = FColor( 240, 30, 20, 0 );
	Mask.SetIndex( 0, 0, 0 );
	Mask.SetIndex( 1, 0, 1 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestDrawTile( Device, Mask, 240.f, 160.f, 160.f, 100.f, 100.f,
		PF_Masked|PF_NoSmooth, FPlane(1.f,1.f,1.f,1.f), 0.f, 0.f, 2.f, 1.f );
	DrawTestSync( Device );
	UBOOL Ok = DrawTestPixel( 280, 210, 20, 40, 180 ) && DrawTestPixel( 360, 210, 240, 30, 20 );
	DrawTestEnd( Device );
	return Ok;
}

static void DrawTestRunTileBlendModes( UGXRenderDevice& Device )
{
	const BYTE R=90, G=130, B=170, DR=70, DG=100, DB=120;
	INT TransR = DrawTestClamp( R + (DR*(255-R)+127)/255 );
	INT TransG = DrawTestClamp( G + (DG*(255-G)+127)/255 );
	INT TransB = DrawTestClamp( B + (DB*(255-B)+127)/255 );
	UBOOL TransOk = DrawTestBlendTile( Device, PF_Translucent|PF_NoSmooth, R,G,B,128,DR,DG,DB,TransR,TransG,TransB );
	DrawTestCheck( "tile-translucent", TransOk );
	INT ModR = DrawTestClamp( (2*R*DR+127)/255 );
	INT ModG = DrawTestClamp( (2*G*DG+127)/255 );
	INT ModB = DrawTestClamp( (2*B*DB+127)/255 );
	UBOOL ModOk = DrawTestBlendTile( Device, PF_Modulated|PF_NoSmooth, R,G,B,255,DR,DG,DB,ModR,ModG,ModB );
	DrawTestCheck( "tile-modulated", ModOk );
	INT HiR = DrawTestClamp( R + (DR*(255-128)+127)/255 );
	INT HiG = DrawTestClamp( G + (DG*(255-128)+127)/255 );
	INT HiB = DrawTestClamp( B + (DB*(255-128)+127)/255 );
	UBOOL HiOk = DrawTestBlendTile( Device, PF_Highlighted|PF_NoSmooth, R,G,B,128,DR,DG,DB,HiR,HiG,HiB );
	DrawTestCheck( "tile-highlighted", HiOk );
}

static void DrawTestRunComplexBasic( UGXRenderDevice& Device )
{
	FDrawTestTexture Base( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Light( TEXF_RGBA7, 1, 1, CID_DynamicMap );
	FDrawTestTexture Macro( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Fog( TEXF_RGBA7, 1, 1, CID_RenderFogMap );
	Base.FillRGBA( 200, 100, 50 );
	Light.FillRGBA7( 64, 64, 64 );
	Macro.FillRGBA( 128, 128, 128 );
	Fog.FillRGBA7( 0, 0, 0, 0 );
	DrawTestBegin( Device );
	DrawTestComplex( Device, Base );
	DrawTestSync( Device );
	UBOOL BaseOk = DrawTestPixel( 320, 240, 200, 100, 50 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-base", BaseOk );

	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, &Light );
	DrawTestSync( Device );
	INT Neutral = DrawTestClamp( (200*2*DrawTestExpand7(64)+127)/255 );
	UBOOL NeutralOk = DrawTestPixel( 320, 240, Neutral, DrawTestClamp((100*2*DrawTestExpand7(64)+127)/255),
		DrawTestClamp((50*2*DrawTestExpand7(64)+127)/255) );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-light-neutral-64", NeutralOk );

	Light.FillRGBA7( 0, 0, 0 );
	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, &Light );
	DrawTestSync( Device );
	UBOOL DarkOk = DrawTestPixel( 320, 240, 0, 0, 0 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-light-dark", DarkOk );

	Light.FillRGBA7( 127, 127, 127 );
	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, &Light );
	DrawTestSync( Device );
	UBOOL BrightOk = DrawTestPixel( 320, 240, 255, 200, 100 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-light-bright-clamp", BrightOk );

	Light.FillRGBA7( 64, 64, 64 );
	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, NULL, &Macro );
	DrawTestSync( Device );
	UBOOL MacroOk = DrawTestPixel( 320, 240, 200, 100, 50 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-base-macro", MacroOk );

	Macro.FillRGBA( 64, 64, 64 );
	Fog.FillRGBA7( 64, 64, 64, 64 );
	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, NULL, NULL, &Fog );
	DrawTestSync( Device );
	INT FogChannel = DrawTestExpand7(64);
	INT FogAlpha = DrawTestExpand7(64);
	UBOOL FogOnlyOk = DrawTestPixel( 320, 240,
		DrawTestClamp(FogChannel+(200*(255-FogAlpha)+127)/255),
		DrawTestClamp(FogChannel+(100*(255-FogAlpha)+127)/255),
		DrawTestClamp(FogChannel+(50*(255-FogAlpha)+127)/255) );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-base-fog-map", FogOnlyOk );

	DrawTestBegin( Device );
	DrawTestComplex( Device, Base, PF_NoSmooth, &Light, &Macro, &Fog );
	DrawTestSync( Device );
	INT L = DrawTestExpand7(64);
	INT F = DrawTestExpand7(64);
	INT MacR = DrawTestClamp((200*2*64+127)/255);
	INT MacG = DrawTestClamp((100*2*64+127)/255);
	INT MacB = DrawTestClamp((50*2*64+127)/255);
	INT LitR = DrawTestClamp((MacR*2*L+127)/255);
	INT LitG = DrawTestClamp((MacG*2*L+127)/255);
	INT LitB = DrawTestClamp((MacB*2*L+127)/255);
	INT FogA = F;
	INT FogR = DrawTestExpand7(64);
	INT FullR = DrawTestClamp(FogR + (LitR*(255-FogA)+127)/255);
	INT FullG = DrawTestClamp(FogR + (LitG*(255-FogA)+127)/255);
	INT FullB = DrawTestClamp(FogR + (LitB*(255-FogA)+127)/255);
	UBOOL FullOk = DrawTestPixel( 320, 240, FullR, FullG, FullB, 18 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-lightmap-macro-fogmap", FullOk );

	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Front( TEXF_RGBA8, 1, 1 );
	Back.FillRGBA( 80, 100, 120 );
	Front.FillRGBA( 40, 180, 220 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestComplex( Device, Front, PF_Translucent|PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL TransOk = DrawTestPixel( 320, 240,
		DrawTestClamp(40+(80*(255-40)+127)/255),
		DrawTestClamp(180+(100*(255-180)+127)/255),
		DrawTestClamp(220+(120*(255-220)+127)/255) );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-translucent", TransOk );

	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestComplex( Device, Front, PF_Modulated|PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL ModOk = DrawTestPixel( 320, 240, DrawTestClamp((2*80*40+127)/255),
		DrawTestClamp((2*100*180+127)/255), DrawTestClamp((2*120*220+127)/255) );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-modulated", ModOk );
}

static void DrawTestRunComplexMaskDetail( UGXRenderDevice& Device )
{
	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Mask( TEXF_P8, 8, 8 );
	FDrawTestTexture Green( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture White( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Black( TEXF_RGBA8, 1, 1 );
	Back.FillRGBA( 20, 40, 180 );
	Green.FillRGBA( 30, 220, 40 );
	White.FillRGBA( 255, 255, 255 );
	Black.FillRGBA( 0, 0, 0 );
	Mask.Palette[1] = FColor( 240, 30, 20, 0 );
	for( INT Y=0; Y<8; ++Y )
		for( INT X=0; X<8; ++X )
			Mask.SetIndex( X, Y, X<4 ? 0 : 1 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestComplex( Device, Mask, PF_Masked|PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL MaskBackgroundOk = DrawTestPixel( 230, 240, 20, 40, 180 );
	DrawTestDrawTile( Device, Green, 160.f, 120.f, 320.f, 240.f, 200.f, PF_NoSmooth,
		FPlane(1.f,1.f,1.f,1.f), 0.f, 0.f, 1.f, 1.f );
	DrawTestSync( Device );
	UBOOL MaskNoZOk = DrawTestPixel( 230, 240, 30, 220, 40 ) && DrawTestPixel( 410, 240, 240, 30, 20 );
	DrawTestEnd( Device );
	DrawTestCheck( "complex-masked-holes-keep-background", MaskBackgroundOk );
	DrawTestCheck( "complex-masked-holes-no-z", MaskNoZOk );

	DrawTestBegin( Device );
	DrawTestComplex( Device, White, PF_NoSmooth, NULL, NULL, NULL, &Black, 100.f );
	DrawTestSync( Device );
	UBOOL NearOk = DrawTestPixel( 320, 240, 0, 0, 0 );
	DrawTestEnd( Device );
	DrawTestCheck( "detail-near", NearOk );

	DrawTestBegin( Device );
	DrawTestComplex( Device, White, PF_NoSmooth, NULL, NULL, NULL, &Black, 500.f, 500.f );
	DrawTestSync( Device );
	UBOOL FarOk = DrawTestPixel( 320, 240, 255, 255, 255 );
	DrawTestEnd( Device );
	DrawTestCheck( "detail-far-unchanged", FarOk );

	DrawTestBegin( Device );
	DrawTestComplex( Device, White, PF_NoSmooth, NULL, NULL, NULL, &Black, 100.f, 500.f );
	DrawTestSync( Device );
	UBOOL ClipOk = DrawTestPixel( 170, 240, 0, 0, 0 ) && DrawTestPixel( 470, 240, 255, 255, 255 );
	DrawTestEnd( Device );
	DrawTestCheck( "detail-crosses-380", ClipOk );

	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestComplex( Device, Mask, PF_Masked|PF_NoSmooth, NULL, NULL, NULL, &Black );
	DrawTestSync( Device );
	UBOOL MaskDetailOk = DrawTestPixel( 230, 240, 20, 40, 180 ) && DrawTestPixel( 410, 240, 0, 0, 0 );
	DrawTestEnd( Device );
	DrawTestCheck( "detail-masked-surface", MaskDetailOk );
}

static void DrawTestGouraud( UGXRenderDevice& Device, FDrawTestTexture& Texture, DWORD Flags,
	FPlane Light, FPlane Fog )
{
	FTransTexture Points[4];
	FTransTexture* Refs[4];
	FLOAT Xs[4] = { 160.f, 480.f, 480.f, 160.f };
	FLOAT Ys[4] = { 120.f, 120.f, 360.f, 360.f };
	for( INT i=0; i<4; ++i )
	{
		appMemzero( &Points[i], sizeof(FTransTexture) );
		Points[i].Point = DrawTestViewPoint( Xs[i], Ys[i], 100.f );
		Points[i].U = (i==1 || i==2) ? (FLOAT)Texture.Info.USize : 0.f;
		Points[i].V = (i>=2) ? (FLOAT)Texture.Info.VSize : 0.f;
		Points[i].Light = Light;
		Points[i].Fog = Fog;
		Refs[i] = &Points[i];
	}
	Device.DrawGouraudPolygon( &GDrawTestFrame, Texture.Info, Refs, 4, Flags, NULL );
}

static void DrawTestRunGouraud( UGXRenderDevice& Device )
{
	FDrawTestTexture White( TEXF_RGBA8, 1, 1 );
	White.FillRGBA( 255, 255, 255 );
	DrawTestBegin( Device );
	DrawTestGouraud( Device, White, PF_Unlit, FPlane(0.5f,0.25f,1.f,1.f), FPlane(0.f,0.f,0.f,0.f) );
	DrawTestSync( Device );
	UBOOL LitOk = DrawTestPixel( 320, 240, 128, 64, 255 );
	DrawTestEnd( Device );
	DrawTestCheck( "gouraud-lit", LitOk );

	DrawTestBegin( Device );
	DrawTestGouraud( Device, White, PF_RenderFog, FPlane(1.f,0.5f,0.f,1.f), FPlane(0.25f,0.f,0.5f,0.5f) );
	DrawTestSync( Device );
	UBOOL FogOk = DrawTestPixel( 320, 240, 191, 64, 128 );
	DrawTestEnd( Device );
	DrawTestCheck( "gouraud-fog", FogOk );

	FDrawTestTexture Dim( TEXF_RGBA8, 1, 1 );
	Dim.FillRGBA( 80, 100, 120 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Dim );
	DrawTestGouraud( Device, White, PF_Modulated, FPlane(0.f,0.f,0.f,0.f), FPlane(0.f,0.f,0.f,0.f) );
	DrawTestSync( Device );
	UBOOL ModOk = DrawTestPixel( 320, 240, 160, 200, 240 );
	DrawTestEnd( Device );
	DrawTestCheck( "gouraud-modulated", ModOk );

	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Mask( TEXF_P8, 2, 1 );
	Back.FillRGBA( 20, 40, 180 );
	Mask.Palette[1] = FColor( 240, 30, 20, 0 );
	Mask.SetIndex( 0, 0, 0 );
	Mask.SetIndex( 1, 0, 1 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestGouraud( Device, Mask, PF_Masked|PF_NoSmooth, FPlane(1.f,1.f,1.f,1.f), FPlane(0.f,0.f,0.f,0.f) );
	DrawTestSync( Device );
	UBOOL MaskOk = DrawTestPixel( 220, 240, 20, 40, 180 ) && DrawTestPixel( 410, 240, 240, 30, 20 );
	DrawTestEnd( Device );
	DrawTestCheck( "gouraud-masked", MaskOk );

	FDrawTestTexture Red( TEXF_RGBA8, 1, 1 );
	Red.FillRGBA( 240, 20, 20 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Back );
	DrawTestGouraud( Device, White, PF_Invisible, FPlane(1.f,1.f,1.f,1.f), FPlane(0.f,0.f,0.f,0.f) );
	DrawTestDrawTile( Device, Red, 160.f, 120.f, 320.f, 240.f, 200.f, PF_NoSmooth,
		FPlane(1.f,1.f,1.f,1.f), 0.f, 0.f, 1.f, 1.f );
	DrawTestSync( Device );
	UBOOL InvisibleOk = DrawTestPixel( 320, 240, 20, 40, 180 );
	DrawTestEnd( Device );
	DrawTestCheck( "gouraud-invisible-occludes", InvisibleOk );
}

static void DrawTestRunDepth( UGXRenderDevice& Device )
{
	FDrawTestTexture Red( TEXF_RGBA8, 1, 1 ), Blue( TEXF_RGBA8, 1, 1 );
	Red.FillRGBA( 220, 30, 30 );
	Blue.FillRGBA( 30, 50, 230 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Red, 160.f, 120.f, 320.f, 240.f, 200.f, PF_NoSmooth );
	DrawTestDrawTile( Device, Blue, 160.f, 120.f, 320.f, 240.f, 100.f, PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL NearLast = DrawTestPixel( 320, 240, 30, 50, 230 );
	DrawTestEnd( Device );
	DrawTestCheck( "z-order-near-after-far", NearLast );

	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Blue, 160.f, 120.f, 320.f, 240.f, 100.f, PF_NoSmooth );
	DrawTestDrawTile( Device, Red, 160.f, 120.f, 320.f, 240.f, 200.f, PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL FarLast = DrawTestPixel( 320, 240, 30, 50, 230 );
	DrawTestEnd( Device );
	DrawTestCheck( "z-order-far-after-near", FarLast );

	FDrawTestTexture HalfAlpha( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Green( TEXF_RGBA8, 1, 1 );
	HalfAlpha.FillRGBA( 255, 0, 0, 128 );
	Green.FillRGBA( 20, 230, 30 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Blue );
	DrawTestDrawTile( Device, HalfAlpha, 160.f, 120.f, 320.f, 240.f, 100.f, PF_Translucent|PF_NoSmooth );
	DrawTestDrawTile( Device, Green, 160.f, 120.f, 320.f, 240.f, 200.f, PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL NoTransZ = DrawTestPixel( 320, 240, 20, 230, 30 );
	DrawTestEnd( Device );
	DrawTestCheck( "translucent-no-z-write", NoTransZ );

	FDrawTestTexture White( TEXF_RGBA8, 1, 1 );
	White.FillRGBA( 255, 255, 255 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Blue, 160.f, 120.f, 320.f, 240.f, 100.f, PF_NoSmooth );
	DrawTestComplex( Device, White, PF_NoSmooth, NULL, NULL, NULL, NULL, 200.f );
	Device.ClearZ( &GDrawTestFrame );
	DrawTestComplex( Device, Red, PF_NoSmooth, NULL, NULL, NULL, NULL, 300.f );
	DrawTestSync( Device );
	UBOOL ClearZOk = DrawTestPixel( 320, 240, 220, 30, 30 );
	DrawTestEnd( Device );
	DrawTestCheck( "clear-z-allows-farther", ClearZOk );
}

static void DrawTestRunTwoSided( UGXRenderDevice& Device )
{
	FDrawTestTexture Base( TEXF_RGBA8, 1, 1 );
	Base.FillRGBA( 200, 120, 40 );
	UBOOL Ok = 1;
	for( INT Reverse=0; Reverse<2; ++Reverse )
	{
		DrawTestBegin( Device );
		DrawTestComplex( Device, Base, PF_NoSmooth, NULL, NULL, NULL, NULL, 100.f, 100.f, Reverse );
		DrawTestSync( Device );
		Ok &= DrawTestPixel( 320, 240, 200, 120, 40 );
		DrawTestEnd( Device );
	}
	DrawTestCheck( "two-sided-both-windings", Ok );
}

static void DrawTestRunSubrectAndSafeArea( UGXRenderDevice& Device )
{
	FDrawTestTexture Red( TEXF_RGBA8, 1, 1 );
	Red.FillRGBA( 220, 30, 30 );
	INT Width = GDrawTestFrame.X;
	INT Height = GDrawTestFrame.Y;
	FSceneNode Sub = GDrawTestFrame;
	Sub.X = Width/2;
	Sub.Y = Height/2;
	Sub.XB = Width/4;
	Sub.YB = Height/4;
	Sub.FX = (FLOAT)Sub.X;
	Sub.FY = (FLOAT)Sub.Y;
	Sub.FX2 = Sub.FX*0.5f;
	Sub.FY2 = Sub.FY*0.5f;
	Sub.Proj.Z = Sub.FX*0.5f;
	DrawTestBegin( Device );
	Device.SetSceneNode( &Sub );
	Device.DrawTile( &Sub, Red.Info, 0.f, 0.f, (FLOAT)Sub.X, (FLOAT)Sub.Y, 0.f, 0.f, 1.f, 1.f,
		NULL, 100.f, FPlane(1.f,1.f,1.f,1.f), FPlane(0.f,0.f,0.f,0.f), PF_NoSmooth );
	DrawTestSync( Device );
	UBOOL SubOk = DrawTestPixel( Width/2, Height/2, 220, 30, 30 ) && DrawTestPixel( Width/8, Height/8, 0, 0, 0 );
	DrawTestEnd( Device );
	DrawTestCheck( "subrect-viewport-scissor", SubOk );

	WiiVideoSetSafeArea( 8 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Red, 0.f, 0.f, (FLOAT)Width, (FLOAT)Height, 100.f, PF_NoSmooth );
	DrawTestSync( Device );
	INT SafeX, SafeY, SafeWidth, SafeHeight;
	WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
	GXColor Outside;
	GX_PokeAlphaRead( GX_READ_NONE );
	GX_PeekARGB( 2, 2, &Outside );
	UBOOL SafeOk = DrawTestPixel( Width/2, Height/2, 220, 30, 30 ) &&
		Outside.r<10 && Outside.g<10 && Outside.b<10 && SafeWidth>0 && SafeHeight>0;
	DrawTestEnd( Device );
	WiiVideoSetSafeArea( 0 );
	DrawTestCheck( "safe-area-8-percent", SafeOk );
}

static void DrawTestRunEndFlash( UGXRenderDevice& Device )
{
	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	Back.FillRGBA( 80, 100, 120 );
	Device.Lock( FPlane(0.25f,0.25f,0.25f,0.f), FPlane(0.2f,0.1f,0.05f,0.f),
		FPlane(0.f,0.f,0.f,1.f), LOCKR_ClearScreen, NULL, NULL );
	Device.SetSceneNode( &GDrawTestFrame );
	DrawTestBackground( Device, Back );
	Device.EndFlash();
	DrawTestSync( Device );
	UBOOL Ok = DrawTestPixel( 320, 240, 91, 76, 73 ) && DrawTestPixel( 20, 20, 91, 76, 73 );
	Device.Unlock( 0 );
	DrawTestCheck( "end-flash-highlighted", Ok );
}

static void DrawTestRun2D( UGXRenderDevice& Device )
{
	FDrawTestTexture Back( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Blue( TEXF_RGBA8, 1, 1 );
	Back.FillRGBA( 0, 0, 0 );
	Blue.FillRGBA( 20, 40, 180 );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Blue, 100.f );
	Device.Draw2DLine( &GDrawTestFrame, FPlane(1.f,0.f,0.f,1.f), LINE_DepthCued,
		FVector(100.f,100.5f,200.f), FVector(300.f,100.5f,200.f) );
	Device.Draw2DLine( &GDrawTestFrame, FPlane(0.f,1.f,0.f,1.f), LINE_None,
		FVector(100.f,200.5f,200.f), FVector(300.f,200.5f,200.f) );
	Device.Draw2DPoint( &GDrawTestFrame, FPlane(1.f,1.f,0.f,1.f), LINE_None, 380.f, 180.f, 420.f, 220.f, 100.f );
	DrawTestSync( Device );
	UBOOL Ok = DrawTestPixel( 200, 100, 20, 40, 180 ) && DrawTestPixel( 200, 200, 0, 255, 0 ) &&
		DrawTestPixel( 400, 200, 255, 255, 0 );
	DrawTestEnd( Device );
	DrawTestCheck( "2d-line-point-depth-cue", Ok );
}

static void DrawTestRunReadPixels( UGXRenderDevice& Device )
{
	INT Width = GDrawTestFrame.X;
	INT Height = GDrawTestFrame.Y;
	FDrawTestTexture Color0( TEXF_RGBA8, 1, 1 ), Color1( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Color2( TEXF_RGBA8, 1, 1 ), Color3( TEXF_RGBA8, 1, 1 );
	Color0.FillRGBA( 220, 20, 30 );
	Color1.FillRGBA( 20, 210, 40 );
	Color2.FillRGBA( 30, 50, 220 );
	Color3.FillRGBA( 220, 210, 20 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Color0, 0.f, 0.f, Width/2.f, Height/2.f, 100.f );
	DrawTestDrawTile( Device, Color1, Width/2.f, 0.f, Width/2.f, Height/2.f, 100.f );
	DrawTestDrawTile( Device, Color2, 0.f, Height/2.f, Width/2.f, Height/2.f, 100.f );
	DrawTestDrawTile( Device, Color3, Width/2.f, Height/2.f, Width/2.f, Height/2.f, 100.f );
	TArray<FColor> Pixels;
	Pixels.AddZeroed( Width*Height );
	Device.ReadPixels( &Pixels(0) );
	UBOOL LockedOk = DrawTestReadPixel(Pixels(Width/4+(Height/4)*Width),220,20,30,DRAW_TOLERANCE) &&
		DrawTestReadPixel(Pixels(3*Width/4+(Height/4)*Width),20,210,40,DRAW_TOLERANCE) &&
		DrawTestReadPixel(Pixels(Width/4+3*Height/4*Width),30,50,220,DRAW_TOLERANCE) &&
		DrawTestReadPixel(Pixels(3*Width/4+3*Height/4*Width),220,210,20,DRAW_TOLERANCE);
	DrawTestCheck( "read-pixels-locked-quadrants", LockedOk );
	Device.Unlock( 1 );
	WiiVideoPresent( 0 );
	Device.ReadPixels( &Pixels(0) );
	UBOOL XfbOk = DrawTestReadPixel(Pixels(Width/4+(Height/4)*Width),220,20,30,DRAW_XFB_TOLERANCE) &&
		DrawTestReadPixel(Pixels(3*Width/4+(Height/4)*Width),20,210,40,DRAW_XFB_TOLERANCE) &&
		DrawTestReadPixel(Pixels(Width/4+3*Height/4*Width),30,50,220,DRAW_XFB_TOLERANCE) &&
		DrawTestReadPixel(Pixels(3*Width/4+3*Height/4*Width),220,210,20,DRAW_XFB_TOLERANCE);
	DrawTestCheck( "read-pixels-presented-xfb", XfbOk );
}

static void DrawTestRunUnlockClearAndRepeatUV( UGXRenderDevice& Device )
{
	FDrawTestTexture Purple( TEXF_RGBA8, 1, 1 );
	FDrawTestTexture Red( TEXF_P8, 2, 1 );
	Purple.FillRGBA( 150, 30, 180 );
	Red.Palette[0] = FColor( 240, 20, 20, 0 );
	Red.Palette[1] = FColor( 20, 230, 30, 255 );
	Red.SetIndex( 0, 0, 0 );
	Red.SetIndex( 1, 0, 1 );
	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Purple, 160.f, 120.f, 320.f, 240.f, 100.f );
	DrawTestEnd( Device );
	DrawTestBegin( Device );
	DrawTestSync( Device );
	UBOOL ColorCleared = DrawTestPixel( 320, 240, 0, 0, 0 );
	FDrawTestTexture Green( TEXF_RGBA8, 1, 1 );
	Green.FillRGBA( 20, 230, 30 );
	DrawTestDrawTile( Device, Green, 160.f, 120.f, 320.f, 240.f, 10000.f );
	DrawTestSync( Device );
	UBOOL Cleared = ColorCleared && DrawTestPixel( 320, 240, 20, 230, 30 );
	DrawTestEnd( Device );
	DrawTestCheck( "unlock-zero-next-lock-clears-color-z", Cleared );

	DrawTestBegin( Device );
	DrawTestDrawTile( Device, Red, 260.f, 180.f, 160.f, 120.f, 100.f, PF_NoSmooth,
		FPlane(1.f,1.f,1.f,1.f), 8193.75f, 0.f, 0.1f, 1.f );
	DrawTestSync( Device );
	UBOOL UvOk = DrawTestPixel( 340, 240, 20, 230, 30 );
	DrawTestEnd( Device );
	DrawTestCheck( "repeat-uv-offset-4096", UvOk );
}

static void DrawTestRunPrecache( UGXRenderDevice& Device )
{
	FDrawTestTexture Tex( TEXF_P8, 64, 64 );
	FGXTextureCacheStats Before, After, Again;
	Device.PrecacheOnFlip = 0;
	Device.Flush( 0 );
	UBOOL Ok = !Device.PrecacheOnFlip;
	Device.Flush( 1 );
	Ok &= Device.PrecacheOnFlip!=0;
	Device.PrecacheOnFlip = 0;
	Device.GetTextureCacheStats( Before );
	Device.PrecacheTexture( Tex.Info, 0 );
	Device.GetTextureCacheStats( After );
	DrawTestBegin( Device );
	DrawTestBackground( Device, Tex );
	DrawTestEnd( Device );
	Device.GetTextureCacheStats( Again );
	Ok &= After.Uploads==Before.Uploads+1 && Again.Uploads==After.Uploads;
	DrawTestCheck( "precache", Ok, "upload counts" );
}

UBOOL RunWiiDrawTest()
{
	guard(RunWiiDrawTest);
	GDrawTestFailed = 0;
	DrawTestSetupFrame();
	UGXRenderDevice* Device = ConstructObject<UGXRenderDevice>( UGXRenderDevice::StaticClass() );
	if( !Device || !Device->Init(NULL,GDrawTestFrame.X,GDrawTestFrame.Y,4,0) )
	{
		DrawTestCheck( "driver-init-null-viewport", 0, "UGXRenderDevice init failed" );
		return 0;
	}
	DrawTestCheck( "tile-position-size-texture-orientation-colour", DrawTestRunTilePosition(*Device) );
	DrawTestCheck( "tile-masked", DrawTestRunMaskedTile(*Device) );
	DrawTestRunTileBlendModes( *Device );
	DrawTestRunComplexBasic( *Device );
	DrawTestRunComplexMaskDetail( *Device );
	DrawTestRunGouraud( *Device );
	DrawTestRunDepth( *Device );
	DrawTestRunTwoSided( *Device );
	DrawTestRunSubrectAndSafeArea( *Device );
	DrawTestRunEndFlash( *Device );
	DrawTestRun2D( *Device );
	DrawTestRunReadPixels( *Device );
	DrawTestRunUnlockClearAndRepeatUV( *Device );
	DrawTestRunPrecache( *Device );
	Device->Exit();
	return !GDrawTestFailed;
	unguard;
}
