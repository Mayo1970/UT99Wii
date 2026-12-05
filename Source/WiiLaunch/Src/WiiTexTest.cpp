#include "Core.h"

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include "Engine.h"
#include "FMallocWii.h"
#include "GXDrv.h"
#include "WiiVideo.h"

// 565/555 palettes plus the RGBA6 EFB round each channel twice.
#define TEX_TOLERANCE 10

static UBOOL GTexFailed = 0;
static QWORD GTexNextID = 0x100000;

struct FTexTest
{
	FTextureInfo Info;
	FMipmapBase Mips[MAX_MIPS];
	TArray<BYTE> Data;
	FColor Palette[256];
	INT BytesPerTexel;

	FTexTest( ETextureFormat Format, INT USize, INT VSize, INT NumMips=1, BYTE CacheBase=CID_RenderTexture )
	{
		appMemzero( &Info, sizeof(Info) );
		BytesPerTexel = Format==TEXF_P8 ? 1 : 4;
		GTexNextID += 256;
		Info.CacheID = GTexNextID | CacheBase;
		Info.PaletteCacheID = GTexNextID | CID_RenderPalette;
		Info.Format = Format;
		Info.UScale = Info.VScale = 1.f;
		Info.USize = Info.UClamp = USize;
		Info.VSize = Info.VClamp = VSize;
		Info.NumMips = NumMips;
		if( Format==TEXF_P8 )
			Info.Palette = Palette;
		for( INT i=0; i<256; ++i )
			Palette[i] = FColor( i, 255-i, i*37, 0 );
		INT Offset = 0;
		for( INT Pass=0; Pass<2; ++Pass )
		{
			if( Pass )
				Data.AddZeroed( Offset );
			Offset = 0;
			for( INT i=0; i<NumMips; ++i )
			{
				Mips[i].USize = Max( 1, USize>>i );
				Mips[i].VSize = Max( 1, VSize>>i );
				Mips[i].DataPtr = Pass ? &Data(Offset) : NULL;
				Info.Mips[i] = &Mips[i];
				Offset += Mips[i].USize * Mips[i].VSize * BytesPerTexel;
			}
		}
	}
	void Fill( INT Mip, BYTE Value )
	{
		appMemset( Mips[Mip].DataPtr, Value, Mips[Mip].USize*Mips[Mip].VSize*BytesPerTexel );
	}
	BYTE* Texel( INT X, INT Y )
	{
		return Mips[0].DataPtr + (Y*Info.USize+X)*BytesPerTexel;
	}
};

static void TexCheck( const char* Name, UBOOL Ok, const char* Detail="check failed" )
{
	printf( "UTW_TEX %s %s%s\n", Name, Ok ? "ok" : "FAIL: ", Ok ? "" : Detail );
	if( !Ok )
		GTexFailed = 1;
}

static void TexState( UBOOL AlphaTest=0, INT TexMap=0 )
{
	Mtx44 Projection;
	Mtx Model;
	INT Width = WiiVideoGetEfbWidth();
	INT Height = WiiVideoGetEfbHeight();
	guOrtho( Projection, 0.f, Height, 0.f, Width, 0.f, 1.f );
	guMtxIdentity( Model );
	GX_LoadProjectionMtx( Projection, GX_ORTHOGRAPHIC );
	GX_LoadPosMtxImm( Model, GX_PNMTX0 );
	GX_SetCurrentMtx( GX_PNMTX0 );
	GX_SetViewport( 0.f, 0.f, Width, Height, 0.f, 1.f );
	GX_SetScissor( 0, 0, Width, Height );
	GX_SetZMode( GX_FALSE, GX_ALWAYS, GX_FALSE );
	GX_SetCullMode( GX_CULL_NONE );
	GX_SetNumChans( 0 );
	GX_SetNumTexGens( 1 );
	GX_SetTexCoordGen( GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY );
	GX_SetNumTevStages( 1 );
	GX_SetTevOrder( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0+TexMap, GX_COLORNULL );
	GX_SetTevOp( GX_TEVSTAGE0, GX_REPLACE );
	GX_SetAlphaCompare( AlphaTest ? GX_GREATER : GX_ALWAYS, 127, GX_AOP_AND, GX_ALWAYS, 0 );
	GX_SetZCompLoc( !AlphaTest );
	GX_SetBlendMode( GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_SET );
	GX_SetColorUpdate( GX_TRUE );
	GX_SetAlphaUpdate( GX_TRUE );
	GX_ClearVtxDesc();
	GX_SetVtxDesc( GX_VA_POS, GX_DIRECT );
	GX_SetVtxDesc( GX_VA_TEX0, GX_DIRECT );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0 );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0 );
}

static void TexBegin( UBOOL AlphaTest=0 )
{
	WiiVideoBeginFrame( 0.f, 0.f, 0.f );
	TexState( AlphaTest );
}

static void TexEnd( FGXTextureCache& Cache, UBOOL VSync=0 )
{
	WiiVideoPresent( VSync );
	Cache.EndFrame();
}

static void TexQuad( INT X, INT Y, INT Width, INT Height, FLOAT UL=1.f, FLOAT VL=1.f, FLOAT U=0.f, FLOAT V=0.f )
{
	GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
	GX_Position3f32( X, Y, 0.f );
	GX_TexCoord2f32( U, V );
	GX_Position3f32( X+Width, Y, 0.f );
	GX_TexCoord2f32( U+UL, V );
	GX_Position3f32( X+Width, Y+Height, 0.f );
	GX_TexCoord2f32( U+UL, V+VL );
	GX_Position3f32( X, Y+Height, 0.f );
	GX_TexCoord2f32( U, V+VL );
	GX_End();
}

static void TexDraw( FGXTextureCache& Cache, FTextureInfo& Info, DWORD Flags, INT X, INT Y, INT Width, INT Height )
{
	Cache.BeginDraw();
	Cache.Bind( 0, Info, Flags );
	TexQuad( X, Y, Width, Height );
}

static UBOOL TexPixel( INT X, INT Y, INT R, INT G, INT B, INT A=-1 )
{
	GXColor C;
	GX_PeekARGB( X, Y, &C );
	UBOOL Ok = Abs(C.r-R)<=TEX_TOLERANCE && Abs(C.g-G)<=TEX_TOLERANCE && Abs(C.b-B)<=TEX_TOLERANCE
		&& (A<0 || Abs(C.a-A)<=TEX_TOLERANCE);
	if( !Ok )
		printf( "UTW_TEX pixel %d,%d is %d,%d,%d,%d, expected %d,%d,%d,%d\n", X, Y, C.r, C.g, C.b, C.a, R, G, B, A );
	return Ok;
}

static UBOOL TexPixel( INT X, INT Y, const FColor& C )
{
	return TexPixel( X, Y, C.R, C.G, C.B );
}

static UBOOL TexP8Equals( FTexTest& Tex, INT X0, INT Y0 )
{
	for( INT Y=0; Y<Tex.Info.VSize; ++Y )
		for( INT X=0; X<Tex.Info.USize; ++X )
			if( !TexPixel( X0+X, Y0+Y, Tex.Palette[*Tex.Texel(X,Y)] ) )
				return 0;
	return 1;
}

static INT Expand7( INT Value )
{
	return (Value<<1) | (Value>>6);
}

static void TestP8( FGXTextureCache& Cache )
{
	FTexTest All( TEXF_P8, 16, 16 );
	for( INT i=0; i<256; ++i )
		All.Data(i) = i;
	TexBegin();
	TexDraw( Cache, All.Info, PF_NoSmooth, 20, 20, 16, 16 );
	GX_DrawDone();
	TexCheck( "p8-opaque-256", TexP8Equals(All,20,20) );
	TexEnd( Cache );

	const INT Sizes[][2] = { {2,2}, {4,16}, {64,2}, {1,1}, {32,8}, {8,1}, {1,8} };
	UBOOL Ok = 1;
	for( INT i=0; i<ARRAY_COUNT(Sizes); ++i )
	{
		FTexTest Small( TEXF_P8, Sizes[i][0], Sizes[i][1] );
		for( INT j=0; j<Small.Data.Num(); ++j )
			Small.Data(j) = j*7+3;
		TexBegin();
		TexDraw( Cache, Small.Info, PF_NoSmooth, 20, 20, Sizes[i][0], Sizes[i][1] );
		GX_DrawDone();
		Ok &= TexP8Equals( Small, 20, 20 );
		TexEnd( Cache );
	}
	TexCheck( "p8-sizes", Ok );
}

static void TestMasked( FGXTextureCache& Cache )
{
	FTexTest Back( TEXF_P8, 8, 8 );
	Back.Fill( 0, 90 );
	FTexTest Tex( TEXF_P8, 8, 8 );
	for( INT i=0; i<64; ++i )
		Tex.Data(i) = (i+(i>>3)) & 1 ? 200 : 0;
	FGXTextureCacheStats Before, After;
	Cache.GetStats( Before );
	TexBegin( 1 );
	TexDraw( Cache, Back.Info, PF_NoSmooth, 20, 20, 8, 8 );
	TexDraw( Cache, Tex.Info, PF_Masked|PF_NoSmooth, 20, 20, 8, 8 );
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 40, 20, 8, 8 );
	GX_DrawDone();
	Cache.GetStats( After );
	UBOOL Ok = TexP8Equals( Tex, 40, 20 );
	for( INT i=0; i<64 && Ok; ++i )
		Ok = TexPixel( 20+(i&7), 20+(i>>3), Tex.Data(i) ? Tex.Palette[200] : Back.Palette[90] );
	TexCheck( "p8-masked", Ok );
	TexCheck( "p8-masked-shares-texels", After.Uploads-Before.Uploads==2 );
	TexEnd( Cache );
}

static void TestMips( FGXTextureCache& Cache )
{
	// One palette index per mip, so the drawn colour names the level.
	const INT Sizes[][2] = { {256,256}, {256,32} };
	UBOOL Ok = 1;
	for( INT Size=0; Size<ARRAY_COUNT(Sizes); ++Size )
	{
		INT W = Sizes[Size][0], H = Sizes[Size][1];
		FTexTest Tex( TEXF_P8, W, H, 9 );
		for( INT i=0; i<9; ++i )
			Tex.Fill( i, i*30+5 );
		TexBegin();
		INT X = 0;
		for( INT i=0; i<9; ++i )
		{
			Cache.BeginDraw();
			Cache.Bind( 0, Tex.Info, 0 );
			// 8x8 pixels of a repeating texture; the texel step selects the mip.
			TexQuad( X, 20, 8, 8, 8.f*(1<<i)/W, 8.f*(1<<i)/H );
			X += 16;
		}
		GX_DrawDone();
		for( INT i=0; i<9; ++i )
			Ok &= TexPixel( i*16+4, 24, Tex.Palette[i*30+5] );
		TexEnd( Cache );
	}
	TexCheck( "p8-mips", Ok );
}

static void FillLight( FTexTest& Tex, INT Seed )
{
	for( INT i=0; i<Tex.Data.Num(); ++i )
		Tex.Data(i) = (i*5+Seed) & 127;
}

static UBOOL LightEquals( FTexTest& Tex, INT X0, INT Y0, UBOOL Fog )
{
	for( INT Y=0; Y<Tex.Info.VSize; ++Y )
		for( INT X=0; X<Tex.Info.USize; ++X )
		{
			BYTE* T = Tex.Texel( Min(X,Tex.Info.UClamp-1), Min(Y,Tex.Info.VClamp-1) );
			if( !TexPixel( X0+X, Y0+Y, Expand7(T[2]), Expand7(T[1]), Expand7(T[0]), Fog ? Expand7(T[3]) : 255 ) )
				return 0;
		}
	return 1;
}

static void TestLight( FGXTextureCache& Cache )
{
	for( INT Fog=0; Fog<2; ++Fog )
	{
		FTexTest Tex( TEXF_RGBA7, 16, 8, 1, Fog ? CID_RenderFogMap : CID_DynamicMap );
		Tex.Info.UClamp = 13;
		Tex.Info.VClamp = 5;
		FillLight( Tex, 11 );
		// The engine leaves the texels outside the clamp uninitialized.
		for( INT Y=0; Y<8; ++Y )
			for( INT X=0; X<16; ++X )
				if( X>=13 || Y>=5 )
					appMemset( Tex.Texel(X,Y), 0xff, 4 );
		FGXTextureCacheStats Before, After;
		Cache.GetStats( Before );
		UBOOL Ok = 1;
		for( INT Change=0; Change<3; ++Change )
		{
			TexBegin();
			TexDraw( Cache, Tex.Info, PF_NoSmooth, 20, 20, 16, 8 );
			GX_DrawDone();
			Ok &= LightEquals( Tex, 20, 20, Fog );
			TexEnd( Cache );
			for( INT Y=0; Y<5; ++Y )
				for( INT X=0; X<13; ++X )
					Tex.Texel(X,Y)[2] = (Tex.Texel(X,Y)[2]+40) & 127;
			Tex.Info.bRealtimeChanged = 1;
		}
		Cache.GetStats( After );
		TexCheck( Fog ? "fogmap" : "lightmap", Ok );
		TexCheck( Fog ? "fogmap-uploads" : "lightmap-uploads",
			(Fog ? After.FogUploads-Before.FogUploads : After.LightUploads-Before.LightUploads)==3 );
	}
}

static void TestRealtime( FGXTextureCache& Cache )
{
	for( INT Light=0; Light<2; ++Light )
	{
		FTexTest Tex( Light ? TEXF_RGBA7 : TEXF_P8, 64, 64, 1, Light ? CID_DynamicMap : CID_RenderTexture );
		Tex.Fill( 0, 20 );
		TexBegin();
		TexDraw( Cache, Tex.Info, PF_NoSmooth, 20, 20, 64, 64 );
		Tex.Fill( 0, 100 );
		Tex.Info.bRealtimeChanged = 1;
		TexDraw( Cache, Tex.Info, PF_NoSmooth, 100, 20, 64, 64 );
		GX_DrawDone();
		FColor Old = Light ? FColor(Expand7(20),Expand7(20),Expand7(20)) : Tex.Palette[20];
		FColor New = Light ? FColor(Expand7(100),Expand7(100),Expand7(100)) : Tex.Palette[100];
		UBOOL Ok = TexPixel( 22, 22, Old ) && TexPixel( 80, 80, Old ) && TexPixel( 102, 22, New ) && TexPixel( 160, 80, New );
		TexCheck( Light ? "realtime-light" : "realtime-p8", Ok && !Tex.Info.bRealtimeChanged );
		TexEnd( Cache );
	}

	// Uses after a flush in the same frame need the same protection.
	FTexTest Tex( TEXF_P8, 8, 8 );
	Tex.Fill( 0, 20 );
	TexBegin();
	Cache.Flush();
	FGXTextureCacheStats Before, After;
	Cache.GetStats( Before );
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 20, 20, 8, 8 );
	Tex.Fill( 0, 100 );
	Tex.Info.bRealtimeChanged = 1;
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 40, 20, 8, 8 );
	Cache.GetStats( After );
	GX_DrawDone();
	TexCheck( "realtime-after-flush", After.GPUSyncs>Before.GPUSyncs && TexPixel(22,22,Tex.Palette[20]) && TexPixel(42,22,Tex.Palette[100]) );
	TexEnd( Cache );
}

static void TestPalettes( FGXTextureCache& Cache )
{
	// A wet texture can switch to the palette of another source texture.
	FTexTest Tex( TEXF_P8, 8, 8 ), Other( TEXF_P8, 8, 8 );
	Tex.Fill( 0, 60 );
	FColor First = Tex.Palette[60];
	Other.Palette[60] = FColor( 250, 10, 130 );
	TexBegin();
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 20, 20, 8, 8 );
	Tex.Info.Palette = Other.Palette;
	Tex.Info.PaletteCacheID = Other.Info.PaletteCacheID;
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 40, 20, 8, 8 );
	GX_DrawDone();
	TexCheck( "palette-switch", TexPixel(22,22,First) && TexPixel(42,22,Other.Palette[60]) );
	TexEnd( Cache );

	// More palettes than the 16 TLUT slots, drawn twice in one frame.
	TArray<FTexTest*> Many;
	for( INT i=0; i<24; ++i )
	{
		FTexTest* T = new FTexTest( TEXF_P8, 8, 8 );
		T->Fill( 0, 1 );
		T->Palette[1] = FColor( i*10, 255-i*10, (i&3)*80 );
		Many.AddItem( T );
	}
	TexBegin();
	for( INT i=0; i<48; ++i )
		TexDraw( Cache, Many(i%24)->Info, PF_NoSmooth, (i%24)*16, 20+(i/24)*16, 8, 8 );
	GX_DrawDone();
	UBOOL Ok = 1;
	for( INT i=0; i<48; ++i )
		Ok &= TexPixel( (i%24)*16+3, 23+(i/24)*16, Many(i%24)->Palette[1] );
	TexCheck( "palette-slots", Ok );
	TexEnd( Cache );

	// Five bound maps keep their own palettes in one draw.
	TexBegin();
	Cache.BeginDraw();
	for( INT i=0; i<5; ++i )
		Cache.Bind( i, Many(i*4)->Info, PF_NoSmooth );
	for( INT i=0; i<5; ++i )
	{
		TexState( 0, i );
		TexQuad( 20+i*16, 20, 8, 8 );
	}
	GX_DrawDone();
	Ok = 1;
	for( INT i=0; i<5; ++i )
		Ok &= TexPixel( 23+i*16, 23, Many(i*4)->Palette[1] );
	TexCheck( "palette-multitexture", Ok );
	TexEnd( Cache );
	for( INT i=0; i<Many.Num(); ++i )
		delete Many(i);
}

static void TestFilter( FGXTextureCache& Cache )
{
	FTexTest Tex( TEXF_P8, 8, 8 );
	for( INT i=0; i<64; ++i )
		Tex.Data(i) = (i&7)<4 ? 0 : 1;
	Tex.Palette[0] = FColor( 0, 0, 0 );
	Tex.Palette[1] = FColor( 255, 255, 255 );
	TexBegin();
	TexDraw( Cache, Tex.Info, PF_NoSmooth, 20, 20, 128, 128 );
	TexDraw( Cache, Tex.Info, 0, 200, 20, 128, 128 );
	GX_DrawDone();
	GXColor Near, Linear;
	GX_PeekARGB( 20+62, 80, &Near );
	GX_PeekARGB( 200+62, 80, &Linear );
	TexCheck( "filter-change", Near.r<16 && Linear.r>64 && Linear.r<192 );
	TexEnd( Cache );
}

static void TestLRU( FGXTextureCache& Cache )
{
	Cache.Flush();
	FTexTest Hot( TEXF_P8, 64, 64 ), Big( TEXF_P8, 256, 256, 9 );
	Hot.Fill( 0, 210 );
	FGXTextureCacheStats Before, After;
	Cache.GetStats( Before );
	QWORD FirstID = Big.Info.CacheID;
	UBOOL Ok = 1, InBudget = 1;
	TexBegin();
	TexDraw( Cache, Hot.Info, PF_NoSmooth, 20, 20, 64, 64 );
	// About 26 MB of textures through the 12 MB cache, 30 per frame.
	for( INT i=0; i<300; ++i )
	{
		for( INT j=0; j<9; ++j )
			Big.Fill( j, i );
		Big.Info.CacheID = FirstID + ((QWORD)(i+1)<<40);
		TexDraw( Cache, Hot.Info, PF_NoSmooth, 20, 20, 64, 64 );
		TexDraw( Cache, Big.Info, PF_NoSmooth, 100, 20, 16, 16 );
		Cache.GetStats( After );
		InBudget &= After.BytesUsed<=WII_TEXTURE_CACHE_BYTES && After.PeakBytes<=WII_TEXTURE_CACHE_BYTES;
		if( i%30==29 )
		{
			GX_DrawDone();
			Ok &= TexPixel( 22, 22, Hot.Palette[210] ) && TexPixel( 105, 25, Big.Palette[i&255] );
			TexEnd( Cache );
			TexBegin();
		}
	}
	TexCheck( "lru-pixels", Ok );
	TexCheck( "lru-budget", InBudget );
	TexCheck( "lru-evictions", After.Evictions>Before.Evictions );
	TexCheck( "lru-hot-survives", After.Uploads-Before.Uploads==301 );
	for( INT j=0; j<9; ++j )
		Big.Fill( j, 77 );
	Big.Info.CacheID = FirstID + ((QWORD)1<<40);
	TexDraw( Cache, Big.Info, PF_NoSmooth, 100, 20, 16, 16 );
	GX_DrawDone();
	TexCheck( "lru-reload", TexPixel(105,25,Big.Palette[77]) );
	TexEnd( Cache );

	// Far more textures than the 4096 table entries.
	FTexTest Tiny( TEXF_P8, 8, 8 );
	Tiny.Fill( 0, 33 );
	FirstID = Tiny.Info.CacheID;
	TexBegin();
	for( INT i=0; i<6000; ++i )
	{
		Tiny.Info.CacheID = FirstID + ((QWORD)(i+1)<<40);
		TexDraw( Cache, Tiny.Info, PF_NoSmooth, 20, 20, 8, 8 );
	}
	GX_DrawDone();
	Cache.GetStats( After );
	TexCheck( "lru-entries", After.Entries<=4096 && After.BytesUsed<=WII_TEXTURE_CACHE_BYTES && TexPixel(22,22,Tiny.Palette[33]) );
	TexEnd( Cache );

	// Textures that cannot all fit while bound: the sixth 1024x1024 must still work.
	Cache.Flush();
	FTexTest Huge( TEXF_P8, 1024, 1024 );
	FirstID = Huge.Info.CacheID;
	Ok = 1;
	TexBegin();
	for( INT i=0; i<16; ++i )
	{
		Huge.Info.CacheID = FirstID + ((QWORD)(i+1)<<40);
		Cache.BeginDraw();
		Ok &= Cache.Bind( 0, Huge.Info, 0 );
	}
	GX_DrawDone();
	Cache.GetStats( After );
	TexCheck( "lru-huge", Ok && After.BytesUsed<=WII_TEXTURE_CACHE_BYTES );
	TexEnd( Cache );
	Cache.Flush();
}

static void TestUnsupported( FGXTextureCache& Cache )
{
	FTexTest Tex( TEXF_P8, 8, 8 );
	Tex.Info.Format = TEXF_DXT1;
	Cache.BeginDraw();
	UBOOL Ok = !Cache.Bind( 0, Tex.Info, 0 );
	Tex.Info.Format = TEXF_P8;
	Tex.Mips[0].DataPtr = NULL;
	Cache.BeginDraw();
	Ok &= !Cache.Bind( 0, Tex.Info, 0 );
	TexCheck( "unsupported-default", Ok );
}

enum { REAL_COUNT = 12 };

static void TestRealTextures( FGXTextureCache& Cache )
{
	const TCHAR* Packages[] = { TEXT("Ancient"), TEXT("ShaneSky"), TEXT("CommandoSkins"), TEXT("UWindowFonts"), TEXT("GreatFire"), TEXT("Crypt"), TEXT("Detail"), TEXT("UTtech1") };
	UTexture* Textures[REAL_COUNT];
	FTextureInfo Infos[REAL_COUNT];
	DWORD Flags[REAL_COUNT];
	INT Count = 0, Unloaded = 0, Lazy = 0, Fire = 0, Masked = 0, Mipped = 0;
	UBOOL Ok = 1;
	UGXRenderDevice* Device = ConstructObject<UGXRenderDevice>( UGXRenderDevice::StaticClass() );
	Device->PrefersDeferredLoad = 1;
	for( INT i=0; i<ARRAY_COUNT(Packages); ++i )
		if( !UObject::LoadPackage( NULL, Packages[i], LOAD_NoWarn ) )
			printf( "UTW_TEX package %s missing\n", appToAnsi(Packages[i]) );
	INT PerPackage[ARRAY_COUNT(Packages)] = { 0 };
	for( TObjectIterator<UTexture> It; It && Count<REAL_COUNT; ++It )
	{
		UTexture* Texture = *It;
		INT Package = INDEX_NONE;
		UObject* Outer = Texture;
		while( Outer->GetOuter() )
			Outer = Outer->GetOuter();
		for( INT i=0; i<ARRAY_COUNT(Packages); ++i )
			if( !appStricmp( Outer->GetName(), Packages[i] ) )
				Package = i;
		UBOOL IsFire = !appStricmp( Texture->GetClass()->GetName(), TEXT("FireTexture") );
		// Most masked textures get the flag from their surfaces, so the group name counts too.
		UBOOL IsMasked = (Texture->PolyFlags & PF_Masked)!=0 || appStrstr( Texture->GetPathName(), TEXT(".Mask.") )!=NULL;
		if( Package==INDEX_NONE || Texture->USize<16 || Texture->VSize<16 || (Texture->bParametric && !IsFire) )
			continue;
		if( PerPackage[Package]>=1 && !(IsFire && !Fire) && !(IsMasked && !Masked) && !(PerPackage[Package]<2 && Count>=8) )
			continue;
		if( IsFire )
			for( INT i=1; i<60; ++i )
				Texture->Update( i/30.0 );

		// Reference texels, then back to the unloaded state for the driver.
		BYTE Reference[16][16];
		INT X0 = Texture->USize/2-8, Y0 = Texture->VSize/2-8;
		FMipmap& Mip = Texture->Mips(0);
		UBOOL WasLazy = Mip.DataArray.Num()==0;
		// The file holds no texels for fire textures, so a load would empty them.
		if( !Texture->bParametric )
			Mip.DataArray.Load();
		for( INT Y=0; Y<16; ++Y )
			for( INT X=0; X<16; ++X )
				Reference[Y][X] = Mip.DataArray( (Y0+Y)*Texture->USize+X0+X );
		if( WasLazy )
			Mip.DataArray.Unload();

		++PerPackage[Package];
		Flags[Count] = (IsMasked ? PF_Masked : 0) | PF_NoSmooth;
		Texture->Lock( Infos[Count], 0.0, 0, Device );
		TexBegin( 1 );
		Cache.BeginDraw();
		Cache.Bind( 0, Infos[Count], Flags[Count] );
		TexQuad( 20, 20, 16, 16, 16.f/Texture->USize, 16.f/Texture->VSize, (FLOAT)X0/Texture->USize, (FLOAT)Y0/Texture->VSize );
		GX_DrawDone();
		INT Counts[256] = { 0 }, Colors = 0;
		for( INT i=0; i<(IsFire ? Mip.DataArray.Num() : 256); ++i )
			Colors += !Counts[IsFire ? Mip.DataArray(i) : Reference[i>>4][i&15]]++;
		UBOOL PixelsOk = !IsFire || Colors>1;
		for( INT Y=0; Y<16; ++Y )
			for( INT X=0; X<16; ++X )
				if( !IsMasked || Reference[Y][X] )
					PixelsOk = PixelsOk && TexPixel( 20+X, 20+Y, Texture->GetColors()[Reference[Y][X]] );
		TexEnd( Cache );
		UBOOL Now = Mip.DataArray.Num()==0;
		Lazy += WasLazy;
		Unloaded += WasLazy && Now;
		printf( "UTW_TEX real %s %dx%d mips=%d masked=%d fire=%d lazy=%d unloaded=%d colors=%d pixels=%s\n", appToAnsi(Texture->GetPathName()),
			Texture->USize, Texture->VSize, Texture->Mips.Num(), IsMasked, IsFire, WasLazy, Now, Colors, PixelsOk ? "ok" : "bad" );
		Ok &= PixelsOk;
		Fire += IsFire;
		Masked += IsMasked;
		Mipped += Texture->Mips.Num()>1;
		Textures[Count++] = Texture;
	}
	TexCheck( "real-pixels", Ok );
	TexCheck( "real-kinds", Count>=8 && Fire && Masked && Mipped );
	TexCheck( "real-unloaded", Lazy>0 && Unloaded==Lazy );

	INT Width = WiiVideoGetEfbWidth()/4;
	INT Height = WiiVideoGetEfbHeight()/3;
	for( INT Frame=0; Frame<60; ++Frame )
	{
		TexBegin( 1 );
		for( INT i=0; i<Count; ++i )
			TexDraw( Cache, Infos[i], Flags[i] & ~PF_NoSmooth, (i%4)*Width, (i/4)*Height, Width, Height );
		TexEnd( Cache, 1 );
	}
}

UBOOL RunWiiTextureTest()
{
	guard(RunWiiTextureTest);
	GTexFailed = 0;
	FGXTextureCache& Cache = *new FGXTextureCache;
	TexCheck( "cache-init", Cache.Init() );
	if( !GTexFailed )
	{
		// Alpha in the EFB for the fog map check.
		GX_SetPixelFmt( GX_PF_RGBA6_Z24, GX_ZC_LINEAR );
		GX_PokeAlphaRead( GX_READ_NONE );
		TestP8( Cache );
		TestMasked( Cache );
		TestMips( Cache );
		TestLight( Cache );
		TestRealtime( Cache );
		TestPalettes( Cache );
		TestFilter( Cache );
		TestUnsupported( Cache );
		TestLRU( Cache );
		TestRealTextures( Cache );
		TCHAR Line[512];
		Cache.GetStatsLine( Line );
		printf( "UTW_GXTEX %s\n", appToAnsi(Line) );
		Cache.Flush();
	}
	delete &Cache;
	return !GTexFailed;
	unguard;
}
