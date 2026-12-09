#include "GXDrv.h"
#include "WiiVideo.h"
#include "FWiiProfile.h"
#include "FMallocWii.h"

#include <gccore.h>
#include <math.h>

namespace
{
	enum
	{
		GXMAP_Base,
		GXMAP_Light,
		GXMAP_Macro,
		GXMAP_Fog,
		GXMAP_Detail,
		GXMAP_Count
	};

	// The low bits of a program key are the surface stages, the others are fixed programs.
	enum
	{
		GXPROG_Macro         = 0x01,
		GXPROG_Light         = 0x02,
		GXPROG_Fog           = 0x04,
		GXPROG_Surface       = 0x10,
		GXPROG_Raster        = 0x20,
		GXPROG_Texture       = 0x30,
		GXPROG_TextureLight  = 0x40,
		GXPROG_GouraudFog    = 0x50,
		GXPROG_Detail        = 0x60,
		GXPROG_DetailMasked  = 0x70,
		GXPROG_None          = 0xff
	};

	const DWORD GXSTATE_None = 0xffffffffu;
	const FLOAT GXNearZ = 1.f;
	const FLOAT GXFarZ = 32768.f;
	// A tile exactly on the near plane could be clipped by rounding.
	const FLOAT GXTileMinZ = 1.001f;
	const FLOAT GXDetailNearZ = 380.f;
	const INT GXDetailMaxPoints = 64;

	struct FGXDrawState
	{
		DWORD Blend;
		DWORD Z;
		DWORD Color;
		DWORD Masked;
		DWORD Program;
		UBOOL SceneValid;
		UBOOL SceneVisible;
		INT X, Y, XB, YB;
		FLOAT FX, FY, ProjZ;
		FLOAT RProjZ, Aspect, RFX2, RFY2, FX2, FY2, ScaleX, ScaleY;
		FPlane ColorMod;
		INT NumColors, NumCoords;
		UBOOL GouraudValid;
		UTexture* GouraudTexture;
		QWORD GouraudCacheID, GouraudPaletteCacheID;
		INT GouraudUSize, GouraudVSize, GouraudNumMips;
		DWORD GouraudFormat, GouraudPolyFlags, GouraudProgram;
	} GState;

	struct FGXMapping
	{
		FLOAT UMult, VMult, UPan, VPan;
		UBOOL Repeats;
	};

	enum
	{
		GXBatchMaxVertices = 65535,
		GXBatchMaxWords = 16384,
		GXVertexMaxWords = 3+2+2*GXMAP_Count
	};

	struct FGXBatchVertex
	{
		FVector Position;
		GXColor Color[2];
		FLOAT Tex[GXMAP_Count][2];
	};

	static DWORD GBatchWords[GXBatchMaxWords];
	static INT GBatchWordCount = 0, GBatchVertexCount = 0;
	static DWORD GFanFirst[GXVertexMaxWords], GFanPrev[GXVertexMaxWords];
	static INT GFanCount = 0, GFanStride = 0;
	static void FlushVertexBatch();

	void InvalidateState()
	{
		FlushVertexBatch();
		GState.Blend = GState.Z = GState.Color = GState.Masked = GXSTATE_None;
		GState.Program = GXPROG_None;
		GState.SceneValid = 0;
		GState.GouraudValid = 0;
	}

	void ClearGouraudCacheKey()
	{
		GState.GouraudValid = 0;
	}

	BYTE ToByte( FLOAT Value )
	{
		// The first test is also false for a NaN.
		if( !(Value > 0.f) )
			return 0;
		return Value >= 1.f ? 255 : (BYTE)(Value*255.f+0.5f);
	}

	void SetZMode( UBOOL Test, UBOOL Write )
	{
		DWORD Key = (Test ? 1 : 0) | (Write ? 2 : 0);
		if( GState.Z==Key )
			return;
		FlushVertexBatch();
		GState.Z = Key;
		// GX writes Z only with the Z test enabled.
		GX_SetZMode( Test || Write, Test ? GX_LEQUAL : GX_ALWAYS, Write ? GX_TRUE : GX_FALSE );
	}

	void SetColorUpdate( UBOOL Enabled )
	{
		DWORD Key = Enabled ? 1 : 0;
		if( GState.Color==Key )
			return;
		FlushVertexBatch();
		GState.Color = Key;
		GX_SetColorUpdate( Enabled ? GX_TRUE : GX_FALSE );
	}

	void SetMasked( BYTE MinAlpha )
	{
		if( GState.Masked==MinAlpha )
			return;
		FlushVertexBatch();
		GState.Masked = MinAlpha;
		GX_SetAlphaCompare( MinAlpha ? GX_GEQUAL : GX_ALWAYS, MinAlpha, GX_AOP_AND, GX_ALWAYS, 0 );
		GX_SetZCompLoc( MinAlpha ? GX_FALSE : GX_TRUE );
	}

	void SetBlend( DWORD PolyFlags, BYTE MaskAlpha=128, UBOOL ZTest=1 )
	{
		// Adjust PolyFlags according to Unreal's precedence rules.
		if( !(PolyFlags & (PF_Translucent|PF_Modulated)) )
			PolyFlags |= PF_Occlude;
		else if( PolyFlags & PF_Translucent )
			PolyFlags &= ~PF_Masked;

		DWORD Blend = PolyFlags & PF_Translucent ? PF_Translucent
			: PolyFlags & PF_Modulated ? PF_Modulated
			: PolyFlags & PF_Highlighted;
		if( GState.Blend!=Blend )
		{
			FlushVertexBatch();
			GState.Blend = Blend;
			if( Blend==PF_Translucent )
				GX_SetBlendMode( GX_BM_BLEND, GX_BL_ONE, GX_BL_INVSRCCLR, GX_LO_CLEAR );
			else if( Blend==PF_Modulated )
				GX_SetBlendMode( GX_BM_BLEND, GX_BL_DSTCLR, GX_BL_SRCCLR, GX_LO_CLEAR );
			else if( Blend==PF_Highlighted )
				GX_SetBlendMode( GX_BM_BLEND, GX_BL_ONE, GX_BL_INVSRCALPHA, GX_LO_CLEAR );
			else
				GX_SetBlendMode( GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR );
		}
		SetColorUpdate( !(PolyFlags & PF_Invisible) );
		SetZMode( ZTest, (PolyFlags & PF_Occlude)!=0 );
		SetMasked( PolyFlags & PF_Masked ? MaskAlpha : 0 );
	}

	// Colour = D + lerp(A,B,C), times 2 when Double. Alpha = AlphaIn.
	void SetStage( u8 Stage, u8 Coord, u32 Map, u8 Channel, u8 A, u8 B, u8 C, u8 D, UBOOL Double, u8 AlphaIn )
	{
		GX_SetTevOrder( Stage, Coord, Map, Channel );
		GX_SetTevColorIn( Stage, A, B, C, D );
		GX_SetTevColorOp( Stage, GX_TEV_ADD, GX_TB_ZERO, Double ? GX_CS_SCALE_2 : GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV );
		GX_SetTevAlphaIn( Stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, AlphaIn );
		GX_SetTevAlphaOp( Stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV );
	}

	void SetVertexFormat( INT NumColors, INT NumCoords )
	{
		GX_ClearVtxDesc();
		GX_SetVtxDesc( GX_VA_POS, GX_DIRECT );
		for( INT i=0; i<NumColors; ++i )
			GX_SetVtxDesc( GX_VA_CLR0+i, GX_DIRECT );
		for( INT i=0; i<NumCoords; ++i )
			GX_SetVtxDesc( GX_VA_TEX0+i, GX_DIRECT );
		GX_SetNumChans( NumColors );
		GX_SetNumTexGens( NumCoords );
	}

	void SetProgram( DWORD Program )
	{
		if( GState.Program==Program )
			return;
		FlushVertexBatch();
		GState.Program = Program;
		INT NumColors = 1, NumCoords = 1, NumStages = 1;
		switch( Program )
		{
			case GXPROG_Raster:
				NumCoords = 0;
				SetStage( GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0,
					GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC, 0, GX_CA_RASA );
				break;
			case GXPROG_Texture:
				NumColors = 0;
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL,
					GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC, 0, GX_CA_TEXA );
				break;
			case GXPROG_TextureLight:
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0,
					GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_ZERO, 0, GX_CA_TEXA );
				break;
			case GXPROG_GouraudFog:
				NumColors = NumStages = 2;
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0,
					GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_ZERO, 0, GX_CA_TEXA );
				SetStage( GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1,
					GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV, 0, GX_CA_APREV );
				break;
			case GXPROG_Detail:
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0+GXMAP_Detail, GX_COLOR0A0,
					GX_CC_HALF, GX_CC_TEXC, GX_CC_RASA, GX_CC_ZERO, 0, GX_CA_TEXA );
				break;
			case GXPROG_DetailMasked:
				// The base alpha keeps the detail out of the holes of the surface.
				NumCoords = NumStages = 2;
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0+GXMAP_Base, GX_COLORNULL,
					GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC, 0, GX_CA_TEXA );
				SetStage( GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP0+GXMAP_Detail, GX_COLOR0A0,
					GX_CC_HALF, GX_CC_TEXC, GX_CC_RASA, GX_CC_ZERO, 0, GX_CA_APREV );
				break;
			default:
				NumColors = 0;
				SetStage( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0+GXMAP_Base, GX_COLORNULL,
					GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC, 0, GX_CA_TEXA );
				if( Program & GXPROG_Macro )
				{
					SetStage( GX_TEVSTAGE0+NumStages, GX_TEXCOORD0+NumStages, GX_TEXMAP0+GXMAP_Macro, GX_COLORNULL,
						GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, 1, GX_CA_APREV );
					++NumStages;
				}
				if( Program & GXPROG_Light )
				{
					SetStage( GX_TEVSTAGE0+NumStages, GX_TEXCOORD0+NumStages, GX_TEXMAP0+GXMAP_Light, GX_COLORNULL,
						GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, 1, GX_CA_APREV );
					++NumStages;
				}
				if( Program & GXPROG_Fog )
				{
					SetStage( GX_TEVSTAGE0+NumStages, GX_TEXCOORD0+NumStages, GX_TEXMAP0+GXMAP_Fog, GX_COLORNULL,
						GX_CC_CPREV, GX_CC_ZERO, GX_CC_TEXA, GX_CC_TEXC, 0, GX_CA_APREV );
					++NumStages;
				}
				NumCoords = NumStages;
				break;
		}
		GX_SetNumTevStages( NumStages );
		SetVertexFormat( NumColors, NumCoords );
		GState.NumColors = NumColors;
		GState.NumCoords = NumCoords;
	}

	void SetFixedState()
	{
		FlushVertexBatch();
		GX_SetCullMode( GX_CULL_NONE );
		GX_SetAlphaUpdate( GX_FALSE );
		GX_SetNumIndStages( 0 );
		GX_SetFog( GX_FOG_NONE, 0.f, 1.f, 0.1f, 1.f, (GXColor){0,0,0,0} );
		GX_SetChanCtrl( GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE );
		GX_SetChanCtrl( GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE );
		GX_SetTevSwapModeTable( GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA );
		for( INT i=0; i<4; ++i )
		{
			GX_SetTevDirect( GX_TEVSTAGE0+i );
			GX_SetTevSwapMode( GX_TEVSTAGE0+i, GX_TEV_SWAP0, GX_TEV_SWAP0 );
			GX_SetTexCoordGen( GX_TEXCOORD0+i, GX_TG_MTX2x4, GX_TG_TEX0+i, GX_IDENTITY );
			GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_TEX0+i, GX_TEX_ST, GX_F32, 0 );
		}
		GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0 );
		GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0 );
		GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0 );
	}

	UBOOL SetScene( FSceneNode* Frame )
	{
		if( !Frame )
			return 0;
		if( GState.SceneValid && GState.X==Frame->X && GState.Y==Frame->Y && GState.XB==Frame->XB && GState.YB==Frame->YB
		&&	GState.FX==Frame->FX && GState.FY==Frame->FY && GState.ProjZ==Frame->Proj.Z )
			return GState.SceneVisible;
		FlushVertexBatch();
		GState.SceneValid = 1;
		GState.SceneVisible = 0;
		GState.X = Frame->X;
		GState.Y = Frame->Y;
		GState.XB = Frame->XB;
		GState.YB = Frame->YB;
		GState.FX = Frame->FX;
		GState.FY = Frame->FY;
		GState.ProjZ = Frame->Proj.Z;
		if( Frame->X<=0 || Frame->Y<=0 || Frame->FX<=0.f || Frame->FY<=0.f || Frame->Proj.Z<=0.f )
			return 0;

		GState.FX2 = Frame->FX*0.5f;
		GState.FY2 = Frame->FY*0.5f;
		GState.RProjZ = GState.FX2/Frame->Proj.Z;
		GState.Aspect = Frame->FY/Frame->FX;
		GState.RFX2 = 2.f*GState.RProjZ/Frame->FX;
		GState.RFY2 = 2.f*GState.RProjZ*GState.Aspect/Frame->FY;

		INT SafeX, SafeY, SafeWidth, SafeHeight;
		WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
		FLOAT ScaleX = (FLOAT)SafeWidth/WiiVideoGetLogicalWidth();
		FLOAT ScaleY = (FLOAT)SafeHeight/WiiVideoGetLogicalHeight();
		GState.ScaleX = ScaleX;
		GState.ScaleY = ScaleY;
		FLOAT Left = SafeX+Frame->XB*ScaleX, Top = SafeY+Frame->YB*ScaleY;
		FLOAT ViewWidth = Frame->X*ScaleX, ViewHeight = Frame->Y*ScaleY;
		INT ClipLeft = Max( appRound(Left), SafeX );
		INT ClipTop = Max( appRound(Top), SafeY );
		INT ClipRight = Min( appRound(Left+ViewWidth), SafeX+SafeWidth );
		INT ClipBottom = Min( appRound(Top+ViewHeight), SafeY+SafeHeight );
		if( ClipRight<=ClipLeft || ClipBottom<=ClipTop )
			return 0;

		Mtx44 Projection;
		Mtx View;
		FLOAT HalfWidth = GState.RProjZ*GXNearZ, HalfHeight = HalfWidth*GState.Aspect;
		guFrustum( Projection, HalfHeight, -HalfHeight, -HalfWidth, HalfWidth, GXNearZ, GXFarZ );
		GX_LoadProjectionMtx( Projection, GX_PERSPECTIVE );
		guMtxScale( View, 1.f, -1.f, -1.f );
		GX_LoadPosMtxImm( View, GX_PNMTX0 );
		GX_SetCurrentMtx( GX_PNMTX0 );
		GX_SetViewport( Left, Top, ViewWidth, ViewHeight, 0.f, 1.f );
		GX_SetScissor( ClipLeft, ClipTop, ClipRight-ClipLeft, ClipBottom-ClipTop );
		GState.SceneVisible = 1;
		return 1;
	}

	void GetMapping( const FTextureInfo& Info, FLOAT UDot, FLOAT VDot, FLOAT PanBias, FGXMapping& Map )
	{
		Map.UMult = 1.f/(Info.UScale*Info.USize);
		Map.VMult = 1.f/(Info.VScale*Info.VSize);
		Map.UPan = UDot+Info.Pan.X+PanBias*Info.UScale;
		Map.VPan = VDot+Info.Pan.Y+PanBias*Info.VScale;
		Map.Repeats = Info.Format!=TEXF_RGBA7;
	}

	// Whole repeats are taken off, because GX loses texel precision far from zero.
	inline FLOAT RepeatBase( FLOAT Min )
	{
		if( Min!=Min )
			return 0.f;
		if( Min>-8388608.f && Min<8388608.f )
		{
			INT i = (INT)Min;
			return (FLOAT)(Min<(FLOAT)i ? i-1 : i);
		}
		return Min;
	}

	void SendTilePosition( FLOAT X, FLOAT Y, FLOAT Z )
	{
		GX_Position3f32( GState.RFX2*Z*(X-GState.FX2), GState.RFY2*Z*(Y-GState.FY2), Z );
	}

	void SendColor( const FPlane& C )
	{
		GX_Color4u8( ToByte(C.X), ToByte(C.Y), ToByte(C.Z), ToByte(C.W) );
	}

	void SetBatchColor( FGXBatchVertex& Vertex, INT Index, FLOAT R, FLOAT G, FLOAT B, FLOAT A )
	{
		Vertex.Color[Index].r = ToByte( R );
		Vertex.Color[Index].g = ToByte( G );
		Vertex.Color[Index].b = ToByte( B );
		Vertex.Color[Index].a = ToByte( A );
	}

	inline DWORD FloatBits( FLOAT Value )
	{
		union { FLOAT F; DWORD D; } Bits;
		Bits.F = Value;
		return Bits.D;
	}

	// Packs a vertex as the FIFO words of the current vertex format (big-endian: RGBA8 is one word).
	void PackVertex( const FGXBatchVertex& Vertex, DWORD* Out )
	{
		*Out++ = FloatBits( Vertex.Position.X );
		*Out++ = FloatBits( Vertex.Position.Y );
		*Out++ = FloatBits( Vertex.Position.Z );
		if( GState.NumColors>0 )
		{
			const GXColor& C = Vertex.Color[0];
			*Out++ = ((DWORD)C.r<<24) | ((DWORD)C.g<<16) | ((DWORD)C.b<<8) | C.a;
		}
		if( GState.NumColors>1 )
		{
			const GXColor& C = Vertex.Color[1];
			*Out++ = ((DWORD)C.r<<24) | ((DWORD)C.g<<16) | ((DWORD)C.b<<8) | C.a;
		}
		if( GState.NumCoords>0 )
		{
			*Out++ = FloatBits(Vertex.Tex[0][0]); *Out++ = FloatBits(Vertex.Tex[0][1]);
		}
		if( GState.NumCoords>1 )
		{
			*Out++ = FloatBits(Vertex.Tex[1][0]); *Out++ = FloatBits(Vertex.Tex[1][1]);
		}
		if( GState.NumCoords>2 )
		{
			*Out++ = FloatBits(Vertex.Tex[2][0]); *Out++ = FloatBits(Vertex.Tex[2][1]);
		}
		if( GState.NumCoords>3 )
		{
			*Out++ = FloatBits(Vertex.Tex[3][0]); *Out++ = FloatBits(Vertex.Tex[3][1]);
		}
		if( GState.NumCoords>4 )
		{
			*Out++ = FloatBits(Vertex.Tex[4][0]); *Out++ = FloatBits(Vertex.Tex[4][1]);
		}
	}

	void FlushVertexBatch()
	{
		if( !GBatchVertexCount )
			return;
		GX_Begin( GX_TRIANGLES, GX_VTXFMT0, GBatchVertexCount );
		WII_PROFILE_GX_PRIMITIVE( GBatchVertexCount );
		for( INT i=0; i<GBatchWordCount; ++i )
			wgPipe->U32 = GBatchWords[i];
		GX_End();
		GBatchVertexCount = GBatchWordCount = 0;
	}

	void BeginFan()
	{
		GFanCount = 0;
		GFanStride = 3+GState.NumColors+2*GState.NumCoords;
	}

	// Fans become triangle lists so that many polygons share one GX_Begin; each point is packed once.
	void AddFanVertex( const FGXBatchVertex& Vertex )
	{
		DWORD Current[GXVertexMaxWords];
		PackVertex( Vertex, GFanCount==0 ? GFanFirst : GFanCount==1 ? GFanPrev : Current );
		if( GFanCount++<2 )
			return;
		INT Stride = GFanStride;
		if( GBatchWordCount+3*Stride>GXBatchMaxWords || GBatchVertexCount+3>GXBatchMaxVertices )
			FlushVertexBatch();
		// Plain loops: a libc memcpy call costs more than these few words.
		DWORD* Out = GBatchWords+GBatchWordCount;
		for( INT i=0; i<Stride; ++i )
		{
			Out[i] = GFanFirst[i];
			Out[Stride+i] = GFanPrev[i];
			Out[2*Stride+i] = GFanPrev[i] = Current[i];
		}
		GBatchWordCount += 3*Stride;
		GBatchVertexCount += 3;
	}

	INT ClipToDetailRange( const FSavedPoly* Poly, FVector* Out )
	{
		INT Count = 0;
		for( INT i=0; i<Poly->NumPts; ++i )
		{
			const FVector& A = Poly->Pts[i]->Point;
			const FVector& B = Poly->Pts[i+1<Poly->NumPts ? i+1 : 0]->Point;
			if( Count+2>GXDetailMaxPoints )
				return 0;
			if( A.Z<GXDetailNearZ )
				Out[Count++] = A;
			if( (A.Z<GXDetailNearZ)!=(B.Z<GXDetailNearZ) )
				Out[Count++] = A+(B-A)*((GXDetailNearZ-A.Z)/(B.Z-A.Z));
		}
		return Count>=3 ? Count : 0;
	}

	// Clears the safe area to the far plane with a quad: GX has no clear outside the EFB copy.
	void DrawClear( const FPlane& Color, UBOOL ClearColor )
	{
		ClearGouraudCacheKey();
		FlushVertexBatch();
		INT SafeX, SafeY, SafeWidth, SafeHeight;
		WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
		Mtx44 Projection;
		Mtx View;
		guOrtho( Projection, 0.f, 1.f, 0.f, 1.f, 0.f, 1.f );
		GX_LoadProjectionMtx( Projection, GX_ORTHOGRAPHIC );
		guMtxIdentity( View );
		GX_LoadPosMtxImm( View, GX_PNMTX0 );
		GX_SetCurrentMtx( GX_PNMTX0 );
		// The depth range puts every pixel on the far plane, where no vertex can be clipped.
		GX_SetViewport( SafeX, SafeY, SafeWidth, SafeHeight, 1.f, 1.f );
		GX_SetScissor( SafeX, SafeY, SafeWidth, SafeHeight );
		SetBlend( 0 );
		SetColorUpdate( ClearColor );
		SetZMode( 0, 1 );
		SetProgram( GXPROG_Raster );
		GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
		WII_PROFILE_GX_PRIMITIVE( 4 );
		for( INT i=0; i<4; ++i )
		{
			GX_Position3f32( i==1 || i==2 ? 1.f : 0.f, i>=2 ? 1.f : 0.f, -0.5f );
			SendColor( Color );
		}
		GX_End();
		InvalidateState();
	}

	void DrawDetail( FGXTextureCache& TextureCache, FSurfaceInfo& Surface, FSurfaceFacet& Facet, const FGXMapping& BaseMap, FLOAT UDot, FLOAT VDot )
	{
		UBOOL Masked = (Surface.PolyFlags & PF_Masked)!=0;
		FGXMapping Maps[2];
		GetMapping( *Surface.DetailTexture, UDot, VDot, 0.f, Maps[0] );
		INT NumMaps = 1;
		if( Masked )
		{
			Maps[1] = Maps[0];
			Maps[0] = BaseMap;
			NumMaps = 2;
		}
		UBOOL Started = 0;
		for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		{
			FVector Pts[GXDetailMaxPoints];
			INT NumPts = ClipToDetailRange( Poly, Pts );
			if( !NumPts )
				continue;
			if( !Started )
			{
				Started = 1;
				SetBlend( PF_Modulated | (Surface.PolyFlags & PF_Masked) );
				SetProgram( Masked ? GXPROG_DetailMasked : GXPROG_Detail );
				TextureCache.BeginBatch();
			}
			FLOAT UV[GXDetailMaxPoints][2][2];
			FLOAT Base[2][2] = { {3.e38f,3.e38f}, {3.e38f,3.e38f} };
			for( INT i=0; i<NumPts; ++i )
			{
				FLOAT U = Facet.MapCoords.XAxis | Pts[i], V = Facet.MapCoords.YAxis | Pts[i];
				for( INT j=0; j<NumMaps; ++j )
				{
					UV[i][j][0] = (U-Maps[j].UPan)*Maps[j].UMult;
					UV[i][j][1] = (V-Maps[j].VPan)*Maps[j].VMult;
					Base[j][0] = Min( Base[j][0], UV[i][j][0] );
					Base[j][1] = Min( Base[j][1], UV[i][j][1] );
				}
			}
			for( INT j=0; j<NumMaps; ++j )
			{
				Base[j][0] = RepeatBase( Base[j][0] );
				Base[j][1] = RepeatBase( Base[j][1] );
			}
			BeginFan();
			for( INT i=0; i<NumPts; ++i )
			{
				FGXBatchVertex Vertex;
				FLOAT Z = Max( Pts[i].Z, 0.01f );
				BYTE Alpha = (BYTE)Clamp<INT>( appRound(100.f*(GXDetailNearZ/Z-1.f)), 0, 255 );
				// A scale toward the eye biases Z and keeps the screen position.
				Vertex.Position = Pts[i]*0.9995f;
				Vertex.Color[0].r = Vertex.Color[0].g = Vertex.Color[0].b = 255;
				Vertex.Color[0].a = Alpha;
				for( INT j=0; j<NumMaps; ++j )
				{
					Vertex.Tex[j][0] = UV[i][j][0]-Base[j][0];
					Vertex.Tex[j][1] = UV[i][j][1]-Base[j][1];
				}
				AddFanVertex( Vertex );
			}
		}
		FlushVertexBatch();
	}

	void YuvToBgra( INT Y, INT Cb, INT Cr, FColor& Out )
	{
		INT C = 298*(Y-16)+128, D = Cb-128, E = Cr-128;
		Out.B = Clamp<INT>( (C+409*E)>>8, 0, 255 );
		Out.G = Clamp<INT>( (C-100*D-208*E)>>8, 0, 255 );
		Out.R = Clamp<INT>( (C+516*D)>>8, 0, 255 );
		Out.A = 255;
	}
}

#ifdef WII_PROFILE
static INT GPrecacheCalls, GPrecacheSkipped;
static DWORD GPrecacheCycles;
#endif

void UGXRenderDevice::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UGXRenderDevice::Lock);
	InvalidateGouraudState();
	FlushBatch();
#ifdef WII_PROFILE
	if( GPrecacheCalls )
	{
		TCHAR Line[512];
		TextureCache.GetStatsLine( Line );
		debugf( TEXT("PROFPRECACHE calls=%i skipped=%i source=%iK ms=%.1f free=%u %s"), GPrecacheCalls, GPrecacheSkipped,
			PrecacheSourceBytes/1024, GPrecacheCycles*GSecondsPerCycle*1000.0, (unsigned)TextureCache.FreeBytes(), Line );
		GPrecacheCalls = GPrecacheSkipped = 0;
		GPrecacheCycles = 0;
	}
#endif
	if( PendingPresent )
		TextureCache.EndFrame();
	PendingPresent = 0;
	Locked = 1;
	if( FlashScale!=FPlane(.5f,.5f,.5f,0.f) || FlashFog!=FPlane(0.f,0.f,0.f,0.f) )
		GState.ColorMod = FPlane( FlashFog.X, FlashFog.Y, FlashFog.Z, 1.f-Min(FlashScale.X*2.f,1.f) );
	else
		GState.ColorMod = FPlane( 0.f, 0.f, 0.f, 0.f );
#ifdef PLATFORM_WII
	while( WiiDynamicTextureCount>0 )
	{
		FWiiDynamicTextureEntry Entry = WiiDynamicTextures[WiiDynamicTextureHead];
		WiiDynamicTextureHead = (WiiDynamicTextureHead+1)&63;
		--WiiDynamicTextureCount;
		if( UObject::GetIndexedObject(Entry.Index)!=Entry.Texture )
		{
#ifdef WII_PROFILE
			++WiiDynamicTexturesInvalid;
#endif
			continue;
		}
		UTexture* Tex = Entry.Texture;
		FTextureInfo T;
		Tex->Lock( T, 0.0, -1, this );
		TextureCache.BeginDraw();
		TextureCache.Bind( GXMAP_Base, T, Tex->PolyFlags & (PF_Masked|PF_NoSmooth) );
		Tex->Unlock( T );
#ifdef WII_PROFILE
		++WiiDynamicTexturesDone;
#endif
		break;
	}
#endif
	// The present and the frame begin change GX state behind the cache.
	InvalidateState();
	SetFixedState();
	if( NeedsClear )
	{
#ifdef WII_PROFILE
		WII_PROFILE_DRAW_SCOPE;
#endif
		DrawClear( ScreenClear, (RenderLockFlags & LOCKR_ClearScreen)!=0 );
	}
	NeedsClear = 0;
	unguard;
}

void UGXRenderDevice::Unlock( UBOOL Blit )
{
	guard(UGXRenderDevice::Unlock);
	InvalidateGouraudState();
	FlushBatch();
	Locked = 0;
	PendingPresent = Blit;
	NeedsClear = !Blit;
	unguard;
}

void UGXRenderDevice::SetSceneNode( FSceneNode* Frame )
{
	guard(UGXRenderDevice::SetSceneNode);
	InvalidateGouraudState();
	if( Locked )
		SetScene( Frame );
	unguard;
}

void UGXRenderDevice::FlushBatch()
{
	InvalidateGouraudState();
	FlushVertexBatch();
	TextureCache.EndBatch();
}

void UGXRenderDevice::InvalidateGouraudState()
{
	ClearGouraudCacheKey();
}

void UGXRenderDevice::DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )
{
	guard(UGXRenderDevice::DrawComplexSurface);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	FlushBatch();
	++ComplexSurfaceCalls;
	if( !Surface.Texture || !SetScene(Frame) )
		return;

	DWORD OtherFlags = Surface.PolyFlags & PF_NoSmooth;
	UBOOL Detail = Surface.DetailTexture && DetailTextures && !(Surface.PolyFlags & (PF_Translucent|PF_Modulated|PF_Invisible));
	TextureCache.BeginDraw();
	TextureCache.Bind( GXMAP_Base, *Surface.Texture, Surface.PolyFlags & (PF_Masked|PF_NoSmooth) );

	// Texture coordinates go in the stage order of SetProgram.
	FLOAT UDot = Facet.MapCoords.XAxis | Facet.MapCoords.Origin;
	FLOAT VDot = Facet.MapCoords.YAxis | Facet.MapCoords.Origin;
	FGXMapping Maps[GXMAP_Count];
	INT NumMaps = 1;
	DWORD Program = GXPROG_Surface;
	GetMapping( *Surface.Texture, UDot, VDot, 0.f, Maps[0] );
	if( Surface.MacroTexture )
	{
		TextureCache.Bind( GXMAP_Macro, *Surface.MacroTexture, OtherFlags );
		GetMapping( *Surface.MacroTexture, UDot, VDot, 0.f, Maps[NumMaps++] );
		Program |= GXPROG_Macro;
	}
	if( Surface.LightMap )
	{
		TextureCache.Bind( GXMAP_Light, *Surface.LightMap, OtherFlags );
		GetMapping( *Surface.LightMap, UDot, VDot, -0.5f, Maps[NumMaps++] );
		Program |= GXPROG_Light;
	}
	UBOOL Fog = 0;
	if( Surface.FogMap )
	{
		TextureCache.Bind( GXMAP_Fog, *Surface.FogMap, OtherFlags );
		Fog = !TextureCache.IsFogMapClear( GXMAP_Fog );
		if( Fog )
		{
			GetMapping( *Surface.FogMap, UDot, VDot, -0.5f, Maps[NumMaps++] );
			Program |= GXPROG_Fog;
		}
	}
	if( Detail )
		TextureCache.Bind( GXMAP_Detail, *Surface.DetailTexture, OtherFlags );

	SetBlend( Surface.PolyFlags );
	SetProgram( Program );
	TextureCache.BeginBatch();
	for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
	{
		INT NumPts = Poly->NumPts;
		if( NumPts<3 )
			continue;
		FLOAT MinU = 3.e38f, MinV = 3.e38f;
		for( INT i=0; i<NumPts; ++i )
		{
			MinU = Min( MinU, Facet.MapCoords.XAxis | Poly->Pts[i]->Point );
			MinV = Min( MinV, Facet.MapCoords.YAxis | Poly->Pts[i]->Point );
		}
		FLOAT Base[GXMAP_Count][2];
		for( INT j=0; j<NumMaps; ++j )
		{
			Base[j][0] = Maps[j].Repeats ? RepeatBase((MinU-Maps[j].UPan)*Maps[j].UMult) : 0.f;
			Base[j][1] = Maps[j].Repeats ? RepeatBase((MinV-Maps[j].VPan)*Maps[j].VMult) : 0.f;
		}
		BeginFan();
		for( INT i=0; i<NumPts; ++i )
		{
			FGXBatchVertex Vertex;
			const FVector& P = Poly->Pts[i]->Point;
			FLOAT U = Facet.MapCoords.XAxis | P, V = Facet.MapCoords.YAxis | P;
			Vertex.Position = P;
			for( INT j=0; j<NumMaps; ++j )
			{
				Vertex.Tex[j][0] = (U-Maps[j].UPan)*Maps[j].UMult-Base[j][0];
				Vertex.Tex[j][1] = (V-Maps[j].VPan)*Maps[j].VMult-Base[j][1];
			}
			AddFanVertex( Vertex );
		}
	}
	FlushVertexBatch();
	if( Detail )
		DrawDetail( TextureCache, Surface, Facet, Maps[0], UDot, VDot );
	FlushBatch();
	unguard;
}

void UGXRenderDevice::DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span )
{
	guard(UGXRenderDevice::DrawGouraudPolygon);
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	++GouraudPolygonCalls;
	if( NumPts<3 || !SetScene(Frame) )
		return;

	UBOOL Modulated = (PolyFlags & PF_Modulated)!=0;
	UBOOL Fog = (PolyFlags & (PF_RenderFog|PF_Translucent|PF_Modulated))==PF_RenderFog;
	DWORD Program = Modulated ? GXPROG_Texture : Fog ? GXPROG_GouraudFog : GXPROG_TextureLight;
	UBOOL RealtimeChanged = Info.bRealtimeChanged;
	UBOOL SameState = GState.GouraudValid && !RealtimeChanged
		&& GState.GouraudTexture==Info.Texture
		&& GState.GouraudCacheID==Info.CacheID
		&& GState.GouraudPaletteCacheID==Info.PaletteCacheID
		&& GState.GouraudUSize==Info.USize && GState.GouraudVSize==Info.VSize
		&& GState.GouraudNumMips==Info.NumMips && GState.GouraudFormat==(DWORD)Info.Format
		&& GState.GouraudPolyFlags==PolyFlags && GState.GouraudProgram==Program;
	if( !SameState )
	{
		InvalidateGouraudState();
		TextureCache.BeginDraw();
		UBOOL Bound = TextureCache.Bind( GXMAP_Base, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
		if( !Bound )
			InvalidateGouraudState();
		SetBlend( PolyFlags );
		SetProgram( Program );
		TextureCache.BeginBatch();
		if( Bound && !RealtimeChanged )
		{
			GState.GouraudTexture = Info.Texture;
			GState.GouraudCacheID = Info.CacheID;
			GState.GouraudPaletteCacheID = Info.PaletteCacheID;
			GState.GouraudUSize = Info.USize;
			GState.GouraudVSize = Info.VSize;
			GState.GouraudNumMips = Info.NumMips;
			GState.GouraudFormat = (DWORD)Info.Format;
			GState.GouraudPolyFlags = PolyFlags;
			GState.GouraudProgram = Program;
			GState.GouraudValid = 1;
		}
	}

	FLOAT UMult = 1.f/(Info.UScale*Info.USize), VMult = 1.f/(Info.VScale*Info.VSize);
	FLOAT MinU = Pts[0]->U, MinV = Pts[0]->V;
	for( INT i=1; i<NumPts; ++i )
	{
		MinU = Min( MinU, Pts[i]->U );
		MinV = Min( MinV, Pts[i]->V );
	}
	FLOAT BaseU = RepeatBase(MinU*UMult), BaseV = RepeatBase(MinV*VMult);
	BeginFan();
	for( INT i=0; i<NumPts; ++i )
	{
		FGXBatchVertex Vertex;
		const FTransTexture* P = Pts[i];
		Vertex.Position = P->Point;
		if( Fog )
		{
			FLOAT Visible = 1.f-Clamp( P->Fog.W, 0.f, 1.f );
			SetBatchColor( Vertex, 0, P->Light.X*Visible, P->Light.Y*Visible, P->Light.Z*Visible, 1.f );
			SetBatchColor( Vertex, 1, P->Fog.X, P->Fog.Y, P->Fog.Z, P->Fog.W );
		}
		else if( !Modulated )
			SetBatchColor( Vertex, 0, P->Light.X, P->Light.Y, P->Light.Z, 1.f );
		Vertex.Tex[0][0] = P->U*UMult-BaseU;
		Vertex.Tex[0][1] = P->V*VMult-BaseV;
		AddFanVertex( Vertex );
	}
	unguard;
}

void UGXRenderDevice::DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags )
{
	guard(UGXRenderDevice::DrawTile);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	++TileCalls;
	if( XL==0.f || YL==0.f || !SetScene(Frame) )
		return;

	UBOOL Modulated = (PolyFlags & PF_Modulated)!=0;
	// Point sampling drops glyph strokes when the EFB has fewer pixels than the viewport (16:9, safe area).
	BYTE MaskAlpha = 128;
	if( (PolyFlags & PF_NoSmooth)
	&&	(Abs(XL)*GState.ScaleX*Info.UScale<0.99f*Abs(UL) || Abs(YL)*GState.ScaleY*Info.VScale<0.99f*Abs(VL)) )
	{
		PolyFlags &= ~PF_NoSmooth;
		// Masked texels are premultiplied: index 0 is transparent black.
		if( (PolyFlags & (PF_Masked|PF_Translucent|PF_Modulated))==PF_Masked )
		{
			PolyFlags |= PF_Highlighted;
			MaskAlpha = 1;
		}
	}
	TextureCache.BeginDraw();
	TextureCache.Bind( GXMAP_Base, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
	// Screen tiles share the near plane, where interpolated Z is not exact enough to order them.
	SetBlend( PolyFlags, MaskAlpha, Z>GXTileMinZ );
	SetProgram( Modulated ? GXPROG_Texture : GXPROG_TextureLight );
	TextureCache.BeginBatch();

	FLOAT UMult = 1.f/(Info.UScale*Info.USize), VMult = 1.f/(Info.VScale*Info.VSize);
	FLOAT U1 = U*UMult, V1 = V*VMult, U2 = (U+UL)*UMult, V2 = (V+VL)*VMult;
	FLOAT BaseU = RepeatBase(Min(U1,U2)), BaseV = RepeatBase(Min(V1,V2));
	Z = Max( Z, GXTileMinZ );
	Color.W = 1.f;
	FGXBatchVertex Vertex;
	if( !Modulated )
		SetBatchColor( Vertex, 0, Color.X, Color.Y, Color.Z, Color.W );
	BeginFan();
	for( INT i=0; i<4; ++i )
	{
		UBOOL Right = i==1 || i==2, Bottom = i>=2;
		FLOAT TileX = Right ? X+XL : X;
		FLOAT TileY = Bottom ? Y+YL : Y;
		Vertex.Position = FVector( GState.RFX2*Z*(TileX-GState.FX2), GState.RFY2*Z*(TileY-GState.FY2), Z );
		Vertex.Tex[0][0] = (Right ? U2 : U1)-BaseU;
		Vertex.Tex[0][1] = (Bottom ? V2 : V1)-BaseV;
		AddFanVertex( Vertex );
	}
	unguard;
}

void UGXRenderDevice::Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 )
{
	guard(UGXRenderDevice::Draw2DLine);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	FlushBatch();
	if( !SetScene(Frame) )
		return;
	SetBlend( 0 );
	SetZMode( LineFlags==LINE_DepthCued, 0 );
	SetProgram( GXPROG_Raster );
	Color.W = 1.f;
	GX_Begin( GX_LINES, GX_VTXFMT0, 2 );
	WII_PROFILE_GX_PRIMITIVE( 2 );
	SendTilePosition( P1.X, P1.Y, Max(P1.Z,GXTileMinZ) );
	SendColor( Color );
	SendTilePosition( P2.X, P2.Y, Max(P2.Z,GXTileMinZ) );
	SendColor( Color );
	GX_End();
	unguard;
}

void UGXRenderDevice::Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z )
{
	guard(UGXRenderDevice::Draw2DPoint);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	FlushBatch();
	if( !SetScene(Frame) )
		return;
	SetBlend( 0 );
	SetZMode( LineFlags==LINE_DepthCued, 0 );
	SetProgram( GXPROG_Raster );
	Color.W = 1.f;
	Z = Max( Z, GXTileMinZ );
	GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
	WII_PROFILE_GX_PRIMITIVE( 4 );
	for( INT i=0; i<4; ++i )
	{
		SendTilePosition( i==1 || i==2 ? X2 : X1, i>=2 ? Y2 : Y1, Z );
		SendColor( Color );
	}
	GX_End();
	unguard;
}

void UGXRenderDevice::EndFlash()
{
	guard(UGXRenderDevice::EndFlash);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	FlushBatch();
	// The last frame can be gone from memory here, so only its cached values are used.
	if( GState.ColorMod==FPlane(0.f,0.f,0.f,0.f) || !GState.SceneValid || !GState.SceneVisible )
		return;
	SetBlend( PF_Highlighted );
	SetZMode( 0, 0 );
	SetProgram( GXPROG_Raster );
	GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
	WII_PROFILE_GX_PRIMITIVE( 4 );
	for( INT i=0; i<4; ++i )
	{
		SendTilePosition( i==1 || i==2 ? GState.FX : 0.f, i>=2 ? GState.FY : 0.f, GXTileMinZ );
		SendColor( GState.ColorMod );
	}
	GX_End();
	unguard;
}

void UGXRenderDevice::ClearZ( FSceneNode* Frame )
{
	guard(UGXRenderDevice::ClearZ);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	WII_PROFILE_DRAW_SCOPE;
#endif
	FlushBatch();
	DrawClear( FPlane(0.f,0.f,0.f,1.f), 0 );
	unguard;
}

void UGXRenderDevice::ReadPixels( FColor* Pixels )
{
	guard(UGXRenderDevice::ReadPixels);
	InvalidateGouraudState();
	FlushBatch();
	if( !Pixels )
		return;
	INT SafeX, SafeY, SafeWidth, SafeHeight;
	WiiVideoGetSafeAreaRect( &SafeX, &SafeY, &SafeWidth, &SafeHeight );
	INT EfbWidth = WiiVideoGetEfbWidth(), EfbHeight = WiiVideoGetEfbHeight();
	if( Locked )
	{
		INT CopyWidth = Align( EfbWidth, 4 ), CopyHeight = Align( EfbHeight, 4 );
		size_t Bytes = CopyWidth*CopyHeight*4;
		// The engine heap, because the libc heap has too little room for a full screen.
		BYTE* Raw = (BYTE*)appMalloc( Bytes+31, TEXT("GXReadPixels") );
		BYTE* Copy = (BYTE*)(((uintptr_t)Raw+31) & ~(uintptr_t)31);
		DCInvalidateRange( Copy, Bytes );
		WiiVideoSetCopyFilter( 0 );
		GX_SetTexCopySrc( 0, 0, CopyWidth, CopyHeight );
		GX_SetTexCopyDst( CopyWidth, CopyHeight, GX_TF_RGBA8, GX_FALSE );
		GX_CopyTex( Copy, GX_FALSE );
		GX_PixModeSync();
#ifdef WII_PROFILE
		WII_PROFILE_TIMER_START(ProfileGPUWaitStart);
#endif
		GX_DrawDone();
#ifdef WII_PROFILE
		WII_PROFILE_GPU_WAIT_END(ProfileGPUWaitStart);
#endif
		WiiVideoSetCopyFilter( 1 );
		DCInvalidateRange( Copy, Bytes );
		for( INT Y=0; Y<Height; ++Y )
		{
			INT SrcY = SafeY+(2*Y+1)*SafeHeight/(2*Height);
			for( INT X=0; X<Width; ++X )
			{
				// RGBA8 tiles are 4x4: 32 bytes of AR pairs, then 32 bytes of GB pairs.
				INT SrcX = SafeX+(2*X+1)*SafeWidth/(2*Width);
				const BYTE* Src = Copy+((SrcY>>2)*(CopyWidth>>2)+(SrcX>>2))*64+((SrcY&3)*4+(SrcX&3))*2;
				FColor& Out = Pixels[Y*Width+X];
				Out.R = Src[33];
				Out.G = Src[32];
				Out.B = Src[1];
				Out.A = 255;
			}
		}
		appFree( Raw );
	}
	else
	{
		// The present cleared the EFB, so the picture is only in the front framebuffer.
		const DWORD* Xfb = (const DWORD*)WiiVideoGetFrontFramebuffer();
		INT XfbWidth = WiiVideoGetXfbWidth(), XfbHeight = WiiVideoGetXfbHeight();
		if( !Xfb )
		{
			appMemzero( Pixels, Width*Height*sizeof(FColor) );
			return;
		}
		for( INT Y=0; Y<Height; ++Y )
		{
			INT SrcY = (SafeY*2*Height+(2*Y+1)*SafeHeight)*XfbHeight/(2*Height*EfbHeight);
			for( INT X=0; X<Width; ++X )
			{
				INT SrcX = SafeX+(2*X+1)*SafeWidth/(2*Width);
				DWORD Pair = Xfb[(SrcY*XfbWidth+SrcX)>>1];
				YuvToBgra( SrcX&1 ? (Pair>>8)&255 : Pair>>24, (Pair>>16)&255, Pair&255, Pixels[Y*Width+X] );
			}
		}
	}
	unguard;
}

// The cache is full: an SD read on first draw stalls 20-40 ms per texture, so keep the source mips in RAM.
// Up to 4 MB, and only while 6 MB of heap stay free for the map's own allocations.
void UGXRenderDevice::PrecacheSource( FTextureInfo& Info )
{
	guard(UGXRenderDevice::PrecacheSource);
	if( !Info.Texture || Info.bParametric || Info.bRealtime || PrecacheSourceBytes>=4*1024*1024 )
		return;
	if( appWiiMalloc().Mem1Free()+appWiiMalloc().Mem2Free() < 6u*1024u*1024u )
		return;
	INT Loaded = 0;
	for( INT i=0; i<Info.NumMips; ++i )
	{
		FMipmap* Mip = (FMipmap*)Info.Mips[i];
		if( Mip && !Mip->DataArray.Num() )
		{
			Mip->DataArray.Load();
			Loaded += Mip->DataArray.Num();
		}
	}
	if( Loaded )
	{
		FWiiDynamicTextureEntry Entry = { (INT)Info.Texture->GetIndex(), Info.Texture };
		PrecacheSources.AddItem( Entry );
		PrecacheSourceBytes += Loaded;
	}
	unguard;
}

void UGXRenderDevice::ReleasePrecacheSources()
{
	guard(UGXRenderDevice::ReleasePrecacheSources);
	for( INT i=0; i<PrecacheSources.Num(); ++i )
	{
		UTexture* Tex = PrecacheSources(i).Texture;
		if( UObject::GetIndexedObject(PrecacheSources(i).Index)!=Tex )
			continue;
		for( INT k=0; k<Tex->Mips.Num(); ++k )
		{
			Tex->Mips(k).DataArray.Unload();
			Tex->Mips(k).DataPtr = NULL;
		}
	}
	PrecacheSources.Empty();
	PrecacheSourceBytes = 0;
	unguard;
}

void UGXRenderDevice::PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags )
{
	guard(UGXRenderDevice::PrecacheTexture);
	InvalidateGouraudState();
#ifdef WII_PROFILE
	++GPrecacheCalls;
	DWORD Start = appCycles();
#endif
	// Larger than any texture, so a precache never evicts; the rest is headroom for lightmaps in play.
	if( TextureCache.FreeBytes()<2*1024*1024 )
	{
#ifdef WII_PROFILE
		++GPrecacheSkipped;
#endif
		PrecacheSource( Info );
		return;
	}
	TextureCache.BeginDraw();
	TextureCache.Bind( GXMAP_Base, Info, PolyFlags & (PF_Masked|PF_NoSmooth) );
#ifdef WII_PROFILE
	GPrecacheCycles += appCycles()-Start;
#endif
	unguard;
}
