#include "EnginePrivate.h"
#include "UnEndianDumpEngine.h"

class FEndianBulkHash
{
public:
	FEndianBulkHash()
	: Hash(2166136261u)
	{}
	void AddByte( BYTE Value )
	{
		Hash = (Hash ^ Value) * 16777619u;
	}
	void AddRaw( const BYTE* Data, INT Length )
	{
		for( INT i=0; i<Length; i++ )
			AddByte( Data[i] );
	}
	void AddU16( _WORD Value )
	{
		AddByte( (BYTE)Value );
		AddByte( (BYTE)(Value >> 8) );
	}
	void AddU32( DWORD Value )
	{
		for( INT i=0; i<4; i++ )
			AddByte( (BYTE)(Value >> (i*8)) );
	}
	void AddU64( QWORD Value )
	{
		for( INT i=0; i<8; i++ )
			AddByte( (BYTE)(Value >> (i*8)) );
	}
	void AddFloat( FLOAT Value )
	{
		union { FLOAT Float; DWORD Bits; } Data;
		Data.Float = Value;
		AddU32( Data.Bits );
	}
	void AddText( const TCHAR* Text )
	{
		DWORD Length = Text ? appStrlen(Text) : 0;
		AddU32( Length );
		for( DWORD i=0; i<Length; i++ )
			AddByte( (BYTE)Text[i] );
	}
	void AddName( FName Name )
	{
		AddText( *Name );
	}
	void AddObject( UObject* Object )
	{
		AddText( Object ? Object->GetPathName() : TEXT("None") );
	}
	DWORD Get() const
	{
		return Hash;
	}
private:
	DWORD Hash;
};

static void AddVector( FEndianBulkHash& Hash, const FVector& V )
{
	Hash.AddFloat( V.X );
	Hash.AddFloat( V.Y );
	Hash.AddFloat( V.Z );
}

static void AddPlane( FEndianBulkHash& Hash, const FPlane& V )
{
	Hash.AddFloat( V.X );
	Hash.AddFloat( V.Y );
	Hash.AddFloat( V.Z );
	Hash.AddFloat( V.W );
}

static void AddBox( FEndianBulkHash& Hash, const FBox& Box )
{
	AddVector( Hash, Box.Min );
	AddVector( Hash, Box.Max );
}

static void AddSphere( FEndianBulkHash& Hash, const FSphere& Sphere )
{
	Hash.AddFloat( Sphere.X );
	Hash.AddFloat( Sphere.Y );
	Hash.AddFloat( Sphere.Z );
	Hash.AddFloat( Sphere.W );
}

static DWORD ReadLE32( const BYTE* Data )
{
	return (DWORD)Data[0] | ((DWORD)Data[1] << 8) | ((DWORD)Data[2] << 16) | ((DWORD)Data[3] << 24);
}

static _WORD ReadLE16( const BYTE* Data )
{
	return (_WORD)(Data[0] | (Data[1] << 8));
}

static void WriteLE16( BYTE* Data, _WORD Value )
{
	Data[0] = (BYTE)Value;
	Data[1] = (BYTE)(Value >> 8);
}

static void WriteLE32( BYTE* Data, DWORD Value )
{
	for( INT i=0; i<4; i++ )
		Data[i] = (BYTE)(Value >> (i*8));
}

static void BuildSyntheticWave( TArray<BYTE>& Wave )
{
	static const SWORD Samples[8] = { -32768, -16384, -8192, -1, 0, 1, 8192, 16384 };
	Wave.Empty();
	Wave.AddZeroed( 60 );
	appMemcpy( &Wave(0), "RIFF", 4 );
	WriteLE32( &Wave(4), 52 );
	appMemcpy( &Wave(8), "WAVEfmt ", 8 );
	WriteLE32( &Wave(16), 16 );
	WriteLE16( &Wave(20), 1 );
	WriteLE16( &Wave(22), 1 );
	WriteLE32( &Wave(24), 22050 );
	WriteLE32( &Wave(28), 44100 );
	WriteLE16( &Wave(32), 2 );
	WriteLE16( &Wave(34), 16 );
	appMemcpy( &Wave(36), "data", 4 );
	WriteLE32( &Wave(40), 16 );
	for( INT i=0; i<ARRAY_COUNT(Samples); i++ )
		WriteLE16( &Wave(44+i*2), (_WORD)Samples[i] );
}

static void DumpSyntheticWave( FOutputDevice& Out, UBOOL Halve )
{
	TArray<BYTE> Wave;
	BuildSyntheticWave( Wave );
	FWaveModInfo Info;
	UBOOL Parsed = Info.ReadWaveInfo( Wave );
	if( Parsed )
	{
		if( Halve )
			Info.HalveData();
		else
			Info.Reduce16to8();
		Info.UpdateWaveData( Wave );
	}
	FEndianBulkHash Hash;
	if( Wave.Num() )
		Hash.AddRaw( &Wave(0), Wave.Num() );
	Out.Logf( TEXT("SELFTEST\tWAVE_%s\t%i\t%i\t%08x"), Halve ? TEXT("HALVE16") : TEXT("REDUCE16TO8"), Parsed, Wave.Num(), Hash.Get() );
}

void appDumpEngineEndianSelfTest( FOutputDevice& Out )
{
	FMeshVert Packed( FVector(-17.f,511.f,-123.f) );
	FVector Decoded = Packed.Vector();
	FEndianBulkHash VertexHash;
	VertexHash.AddU32( GET_MESHVERT_DWORD(Packed) );
	AddVector( VertexHash, Decoded );
	Out.Logf( TEXT("SELFTEST\tMESHVERT\t%08x\t%g\t%g\t%g\t%08x"), GET_MESHVERT_DWORD(Packed), Decoded.X, Decoded.Y, Decoded.Z, VertexHash.Get() );

	FColor Color( 0x12, 0x34, 0x56, 0x78 );
	Out.Logf( TEXT("SELFTEST\tCOLOR\t%08x\t%04x\t%04x"), Color.TrueColor(), Color.HiColor565(), Color.HiColor555() );
	DumpSyntheticWave( Out, 0 );
	DumpSyntheticWave( Out, 1 );
}

static void DumpTextureMip( UTexture* Texture, FMipmap& Mip, INT Index, UBOOL Compressed, FOutputDevice& Out )
{
	Mip.DataArray.Load();
	FEndianBulkHash Hash;
	if( Mip.DataArray.Num() )
		Hash.AddRaw( &Mip.DataArray(0), Mip.DataArray.Num() );
	Out.Logf( TEXT("BULK\tTEX_MIP\t%s\t%s\t%i\t%i\t%i\t%i\t%i\t%i\t%08x"),
		Texture->GetPathName(), Compressed ? TEXT("COMP") : TEXT("NATIVE"), Index,
		Mip.USize, Mip.VSize, Mip.UBits, Mip.VBits, Mip.DataArray.Num(), Hash.Get() );
	Mip.DataArray.Unload();
}

static void DumpTexture( UTexture* Texture, FOutputDevice& Out )
{
	for( INT i=0; i<Texture->Mips.Num(); i++ )
		DumpTextureMip( Texture, Texture->Mips(i), i, 0, Out );
	for( INT i=0; i<Texture->CompMips.Num(); i++ )
		DumpTextureMip( Texture, Texture->CompMips(i), i, 1, Out );
}

static void DumpPalette( UPalette* Palette, FOutputDevice& Out )
{
	FEndianBulkHash Hash;
	FString Decoded(TEXT(""));
	for( INT i=0; i<Palette->Colors.Num(); i++ )
	{
		const FColor& Color = Palette->Colors(i);
		Hash.AddByte(Color.R);
		Hash.AddByte(Color.G);
		Hash.AddByte(Color.B);
		Hash.AddByte(Color.A);
		Decoded += FString::Printf( TEXT("%s%02x%02x%02x%02x"), i ? TEXT(",") : TEXT(""), Color.R, Color.G, Color.B, Color.A );
	}
	Out.Logf( TEXT("BULK\tPALETTE\t%s\t%i\t%08x\t%s"), Palette->GetPathName(), Palette->Colors.Num(), Hash.Get(), *Decoded );
}

static void DumpFont( UFont* Font, FOutputDevice& Out )
{
	FEndianBulkHash Hash;
	FString FontPath = Font->GetPathName();
	Hash.AddU32( Font->CharactersPerPage );
	Hash.AddU32( Font->Pages.Num() );
	for( INT p=0; p<Font->Pages.Num(); p++ )
	{
		FFontPage& Page = Font->Pages(p);
		Hash.AddObject( Page.Texture );
		Hash.AddU32( Page.Characters.Num() );
		FEndianBulkHash PageHash;
		for( INT c=0; c<Page.Characters.Num(); c++ )
		{
			FFontCharacter& Character = Page.Characters(c);
			PageHash.AddU32( Character.StartU );
			PageHash.AddU32( Character.StartV );
			PageHash.AddU32( Character.USize );
			PageHash.AddU32( Character.VSize );
		}
		Hash.AddU32( PageHash.Get() );
		FString TexturePath = Page.Texture ? Page.Texture->GetPathName() : TEXT("None");
		Out.Logf( TEXT("BULK\tFONT_PAGE\t%s\t%i\t%s\t%i\t%08x"), *FontPath, p, *TexturePath, Page.Characters.Num(), PageHash.Get() );
	}
	Out.Logf( TEXT("BULK\tFONT\t%s\t%i\t%i\t%08x"), *FontPath, Font->Pages.Num(), Font->CharactersPerPage, Hash.Get() );
}

static void DumpMesh( UMesh* Mesh, FOutputDevice& Out )
{
	Mesh->Verts.Load();
	FEndianBulkHash VertHash;
	for( INT i=0; i<Mesh->Verts.Num(); i++ )
		AddVector( VertHash, Mesh->Verts(i).Vector() );
	Out.Logf( TEXT("BULK\tMESH_VERTS\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->Verts.Num(), VertHash.Get() );
	Mesh->Verts.Unload();

	Mesh->Tris.Load();
	FEndianBulkHash TriHash;
	for( INT i=0; i<Mesh->Tris.Num(); i++ )
	{
		FMeshTri& Tri = Mesh->Tris(i);
		for( INT j=0; j<3; j++ )
		{
			TriHash.AddU16( Tri.iVertex[j] );
			TriHash.AddByte( Tri.Tex[j].U );
			TriHash.AddByte( Tri.Tex[j].V );
		}
		TriHash.AddU32( Tri.PolyFlags );
		TriHash.AddU32( Tri.TextureIndex );
	}
	Out.Logf( TEXT("BULK\tMESH_TRIS\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->Tris.Num(), TriHash.Get() );
	Mesh->Tris.Unload();

	Mesh->Connects.Load();
	FEndianBulkHash ConnectHash;
	for( INT i=0; i<Mesh->Connects.Num(); i++ )
	{
		ConnectHash.AddU32( Mesh->Connects(i).NumVertTriangles );
		ConnectHash.AddU32( Mesh->Connects(i).TriangleListOffset );
	}
	Out.Logf( TEXT("BULK\tMESH_CONNECTS\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->Connects.Num(), ConnectHash.Get() );
	Mesh->Connects.Unload();

	Mesh->VertLinks.Load();
	FEndianBulkHash LinkHash;
	for( INT i=0; i<Mesh->VertLinks.Num(); i++ )
		LinkHash.AddU32( Mesh->VertLinks(i) );
	Out.Logf( TEXT("BULK\tMESH_VERTLINKS\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->VertLinks.Num(), LinkHash.Get() );
	Mesh->VertLinks.Unload();

	FEndianBulkHash SeqHash;
	for( INT i=0; i<Mesh->AnimSeqs.Num(); i++ )
	{
		FMeshAnimSeq& Seq = Mesh->AnimSeqs(i);
		SeqHash.AddName( Seq.Name );
		SeqHash.AddName( Seq.Group );
		SeqHash.AddU32( Seq.StartFrame );
		SeqHash.AddU32( Seq.NumFrames );
		SeqHash.AddFloat( Seq.Rate );
		SeqHash.AddU32( Seq.Notifys.Num() );
		for( INT j=0; j<Seq.Notifys.Num(); j++ )
		{
			SeqHash.AddFloat( Seq.Notifys(j).Time );
			SeqHash.AddName( Seq.Notifys(j).Function );
		}
	}
	Out.Logf( TEXT("BULK\tMESH_ANIMSEQS\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->AnimSeqs.Num(), SeqHash.Get() );

	FEndianBulkHash TextureHash;
	for( INT i=0; i<Mesh->Textures.Num(); i++ )
		TextureHash.AddObject( Mesh->Textures(i) );
	Out.Logf( TEXT("BULK\tMESH_TEXTURES\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->Textures.Num(), TextureHash.Get() );
	Out.Logf( TEXT("BULK\tMESH_INFO\t%s\t%i\t%i\t%08x\t%08x"), Mesh->GetPathName(), Mesh->FrameVerts, Mesh->AnimFrames, Mesh->AndFlags, Mesh->OrFlags );
	FEndianBulkHash BoundsHash;
	for( INT i=0; i<Mesh->BoundingBoxes.Num(); i++ ) AddBox( BoundsHash, Mesh->BoundingBoxes(i) );
	for( INT i=0; i<Mesh->BoundingSpheres.Num(); i++ ) AddSphere( BoundsHash, Mesh->BoundingSpheres(i) );
	Out.Logf( TEXT("BULK\tMESH_BOUNDS\t%s\t%i\t%i\t%08x"), Mesh->GetPathName(), Mesh->BoundingBoxes.Num(), Mesh->BoundingSpheres.Num(), BoundsHash.Get() );
	FEndianBulkHash TransformHash;
	AddVector( TransformHash, Mesh->Scale );
	AddVector( TransformHash, Mesh->Origin );
	TransformHash.AddU32( Mesh->RotOrigin.Pitch );
	TransformHash.AddU32( Mesh->RotOrigin.Yaw );
	TransformHash.AddU32( Mesh->RotOrigin.Roll );
	Out.Logf( TEXT("BULK\tMESH_TRANSFORM\t%s\t%08x"), Mesh->GetPathName(), TransformHash.Get() );

	ULodMesh* LodMesh = Cast<ULodMesh>(Mesh);
	if( LodMesh )
	{
		FEndianBulkHash CollapsePointHash;
		for( INT i=0; i<LodMesh->CollapsePointThus.Num(); i++ )
			CollapsePointHash.AddU16( LodMesh->CollapsePointThus(i) );
		Out.Logf( TEXT("BULK\tLOD_COLLAPSE_POINTS\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->CollapsePointThus.Num(), CollapsePointHash.Get() );

		FEndianBulkHash FaceLevelHash;
		for( INT i=0; i<LodMesh->FaceLevel.Num(); i++ )
			FaceLevelHash.AddU16( LodMesh->FaceLevel(i) );
		Out.Logf( TEXT("BULK\tLOD_FACE_LEVELS\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->FaceLevel.Num(), FaceLevelHash.Get() );

		FEndianBulkHash FaceHash;
		for( INT i=0; i<LodMesh->Faces.Num(); i++ )
		{
			for( INT j=0; j<3; j++ ) FaceHash.AddU16( LodMesh->Faces(i).iWedge[j] );
			FaceHash.AddU16( LodMesh->Faces(i).MaterialIndex );
		}
		Out.Logf( TEXT("BULK\tLOD_FACES\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->Faces.Num(), FaceHash.Get() );

		FEndianBulkHash CollapseWedgeHash;
		for( INT i=0; i<LodMesh->CollapseWedgeThus.Num(); i++ )
			CollapseWedgeHash.AddU16( LodMesh->CollapseWedgeThus(i) );
		Out.Logf( TEXT("BULK\tLOD_COLLAPSE_WEDGES\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->CollapseWedgeThus.Num(), CollapseWedgeHash.Get() );

		FEndianBulkHash WedgeHash;
		for( INT i=0; i<LodMesh->Wedges.Num(); i++ )
		{
			WedgeHash.AddU16( LodMesh->Wedges(i).iVertex );
			WedgeHash.AddByte( LodMesh->Wedges(i).TexUV.U );
			WedgeHash.AddByte( LodMesh->Wedges(i).TexUV.V );
		}
		Out.Logf( TEXT("BULK\tLOD_WEDGES\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->Wedges.Num(), WedgeHash.Get() );

		FEndianBulkHash MaterialHash;
		for( INT i=0; i<LodMesh->Materials.Num(); i++ )
		{
			MaterialHash.AddU32( LodMesh->Materials(i).PolyFlags );
			MaterialHash.AddU32( LodMesh->Materials(i).TextureIndex );
		}
		Out.Logf( TEXT("BULK\tLOD_MATERIALS\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->Materials.Num(), MaterialHash.Get() );

		FEndianBulkHash SpecialFaceHash;
		for( INT i=0; i<LodMesh->SpecialFaces.Num(); i++ )
		{
			for( INT j=0; j<3; j++ ) SpecialFaceHash.AddU16( LodMesh->SpecialFaces(i).iWedge[j] );
			SpecialFaceHash.AddU16( LodMesh->SpecialFaces(i).MaterialIndex );
		}
		Out.Logf( TEXT("BULK\tLOD_SPECIAL_FACES\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->SpecialFaces.Num(), SpecialFaceHash.Get() );

		FEndianBulkHash RemapHash;
		for( INT i=0; i<LodMesh->RemapAnimVerts.Num(); i++ ) RemapHash.AddU16( LodMesh->RemapAnimVerts(i) );
		Out.Logf( TEXT("BULK\tLOD_REMAP\t%s\t%i\t%08x"), Mesh->GetPathName(), LodMesh->RemapAnimVerts.Num(), RemapHash.Get() );
		FEndianBulkHash LodInfoHash;
		LodInfoHash.AddU32( LodMesh->ModelVerts );
		LodInfoHash.AddU32( LodMesh->SpecialVerts );
		LodInfoHash.AddU32( LodMesh->OldFrameVerts );
		LodInfoHash.AddU32( LodMesh->LODMinVerts );
		LodInfoHash.AddFloat( LodMesh->MeshScaleMax );
		LodInfoHash.AddFloat( LodMesh->LODStrength );
		LodInfoHash.AddFloat( LodMesh->LODMorph );
		LodInfoHash.AddFloat( LodMesh->LODZDisplace );
		LodInfoHash.AddFloat( LodMesh->LODHysteresis );
		Out.Logf( TEXT("BULK\tLOD_INFO\t%s\t%i\t%i\t%i\t%i\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%08x"),
			Mesh->GetPathName(), LodMesh->ModelVerts, LodMesh->SpecialVerts, LodMesh->OldFrameVerts, LodMesh->LODMinVerts,
			LodMesh->MeshScaleMax, LodMesh->LODStrength, LodMesh->LODMorph, LodMesh->LODZDisplace, LodMesh->LODHysteresis, LodInfoHash.Get() );
	}
	FEndianBulkHash TextureLODHash;
	for( INT i=0; i<Mesh->TextureLOD.Num(); i++ ) TextureLODHash.AddFloat( Mesh->TextureLOD(i) );
	Out.Logf( TEXT("BULK\tMESH_TEXTURE_LOD\t%s\t%i\t%08x"), Mesh->GetPathName(), Mesh->TextureLOD.Num(), TextureLODHash.Get() );
}

static void DumpPolys( UPolys* Polys, FOutputDevice& Out )
{
	FEndianBulkHash Hash;
	for( INT i=0; i<Polys->Element.Num(); i++ )
	{
		FPoly& Poly = Polys->Element(i);
		Hash.AddU32( Poly.NumVertices );
		AddVector( Hash, Poly.Base );
		AddVector( Hash, Poly.Normal );
		AddVector( Hash, Poly.TextureU );
		AddVector( Hash, Poly.TextureV );
		for( INT j=0; j<Poly.NumVertices; j++ ) AddVector( Hash, Poly.Vertex[j] );
		Hash.AddU32( Poly.PolyFlags );
		Hash.AddObject( Poly.Actor );
		Hash.AddObject( Poly.Texture );
		Hash.AddName( Poly.ItemName );
		Hash.AddU32( Poly.iLink );
		Hash.AddU32( Poly.iBrushPoly );
		Hash.AddU16( Poly.PanU );
		Hash.AddU16( Poly.PanV );
	}
	Out.Logf( TEXT("BULK\tPOLYS\t%s\t%i\t%08x"), Polys->GetPathName(), Polys->Element.Num(), Hash.Get() );
}

static void DumpModel( UModel* Model, FOutputDevice& Out )
{
	FEndianBulkHash Hash;
	for( INT i=0; i<Model->Vectors.Num(); i++ ) AddVector( Hash, Model->Vectors(i) );
	Out.Logf( TEXT("BULK\tMODEL_VECTORS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Vectors.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Points.Num(); i++ ) AddVector( Hash, Model->Points(i) );
	Out.Logf( TEXT("BULK\tMODEL_POINTS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Points.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Nodes.Num(); i++ )
	{
		FBspNode& Node = Model->Nodes(i);
		AddPlane( Hash, Node.Plane );
		Hash.AddU64( Node.ZoneMask );
		Hash.AddU32( Node.iVertPool );
		Hash.AddU32( Node.iSurf );
		Hash.AddU32( Node.iBack );
		Hash.AddU32( Node.iFront );
		Hash.AddU32( Node.iPlane );
		Hash.AddU32( Node.iCollisionBound );
		Hash.AddU32( Node.iRenderBound );
		Hash.AddByte( Node.iZone[0] );
		Hash.AddByte( Node.iZone[1] );
		Hash.AddByte( Node.NumVertices );
		Hash.AddByte( Node.NodeFlags );
		Hash.AddU32( Node.iLeaf[0] );
		Hash.AddU32( Node.iLeaf[1] );
	}
	Out.Logf( TEXT("BULK\tMODEL_NODES\t%s\t%i\t%08x"), Model->GetPathName(), Model->Nodes.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Surfs.Num(); i++ )
	{
		FBspSurf& Surf = Model->Surfs(i);
		Hash.AddObject( Surf.Texture );
		Hash.AddU32( Surf.PolyFlags );
		Hash.AddU32( Surf.pBase );
		Hash.AddU32( Surf.vNormal );
		Hash.AddU32( Surf.vTextureU );
		Hash.AddU32( Surf.vTextureV );
		Hash.AddU32( Surf.iLightMap );
		Hash.AddU32( Surf.iBrushPoly );
		Hash.AddU16( Surf.PanU );
		Hash.AddU16( Surf.PanV );
		Hash.AddObject( Surf.Actor );
		Hash.AddU32( Surf.Decals.Num() );
		for( INT j=0; j<Surf.Decals.Num(); j++ )
		{
			for( INT k=0; k<4; k++ ) AddVector( Hash, Surf.Decals(j).Vertices[k] );
			Hash.AddObject( Surf.Decals(j).Actor );
			Hash.AddU32( Surf.Decals(j).Nodes.Num() );
			for( INT k=0; k<Surf.Decals(j).Nodes.Num(); k++ ) Hash.AddU32( Surf.Decals(j).Nodes(k) );
		}
		Hash.AddU32( Surf.Nodes.Num() );
		for( INT j=0; j<Surf.Nodes.Num(); j++ ) Hash.AddU32( Surf.Nodes(j) );
	}
	Out.Logf( TEXT("BULK\tMODEL_SURFS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Surfs.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Verts.Num(); i++ )
	{
		Hash.AddU32( Model->Verts(i).pVertex );
		Hash.AddU32( Model->Verts(i).iSide );
	}
	Out.Logf( TEXT("BULK\tMODEL_VERTS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Verts.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->LightMap.Num(); i++ )
	{
		FLightMapIndex& Index = Model->LightMap(i);
		Hash.AddU32( Index.DataOffset );
		Hash.AddU32( Index.iLightActors );
		AddVector( Hash, Index.Pan );
		Hash.AddFloat( Index.UScale );
		Hash.AddFloat( Index.VScale );
		Hash.AddU32( Index.UClamp );
		Hash.AddU32( Index.VClamp );
	}
	Out.Logf( TEXT("BULK\tMODEL_LIGHTMAP_INDICES\t%s\t%i\t%08x"), Model->GetPathName(), Model->LightMap.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	if( Model->LightBits.Num() ) Hash.AddRaw( &Model->LightBits(0), Model->LightBits.Num() );
	Out.Logf( TEXT("BULK\tMODEL_LIGHTBITS\t%s\t%i\t%08x"), Model->GetPathName(), Model->LightBits.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Bounds.Num(); i++ ) AddBox( Hash, Model->Bounds(i) );
	Out.Logf( TEXT("BULK\tMODEL_BOUNDS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Bounds.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->LeafHulls.Num(); i++ ) Hash.AddU32( Model->LeafHulls(i) );
	Out.Logf( TEXT("BULK\tMODEL_LEAF_HULLS\t%s\t%i\t%08x"), Model->GetPathName(), Model->LeafHulls.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Leaves.Num(); i++ )
	{
		Hash.AddU32( Model->Leaves(i).iZone );
		Hash.AddU32( Model->Leaves(i).iPermeating );
		Hash.AddU32( Model->Leaves(i).iVolumetric );
		Hash.AddU64( Model->Leaves(i).VisibleZones );
	}
	Out.Logf( TEXT("BULK\tMODEL_LEAVES\t%s\t%i\t%08x"), Model->GetPathName(), Model->Leaves.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	for( INT i=0; i<Model->Lights.Num(); i++ ) Hash.AddObject( Model->Lights(i) );
	Out.Logf( TEXT("BULK\tMODEL_LIGHTS\t%s\t%i\t%08x"), Model->GetPathName(), Model->Lights.Num(), Hash.Get() );

	Hash = FEndianBulkHash();
	Hash.AddU32( Model->NumZones );
	for( INT i=0; i<Model->NumZones; i++ )
	{
		Hash.AddObject( Model->Zones[i].ZoneActor );
		Hash.AddU64( Model->Zones[i].Connectivity );
		Hash.AddU64( Model->Zones[i].Visibility );
	}
	Out.Logf( TEXT("BULK\tMODEL_ZONES\t%s\t%i\t%08x"), Model->GetPathName(), Model->NumZones, Hash.Get() );
}

static void DumpSound( USound* Sound, FOutputDevice& Out )
{
	Sound->Data.Load();
	FEndianBulkHash Hash;
	if( Sound->Data.Num() ) Hash.AddRaw( &Sound->Data(0), Sound->Data.Num() );
	FWaveModInfo Wave;
	Wave.pSampleLoop = NULL;
	Wave.SampleLoopsNum = 0;
	UBOOL IsWave = Sound->Data.Num() >= (INT)sizeof(FRiffWaveHeader) && Sound->FileType == FName(TEXT("WAV"))
		? Wave.ReadWaveInfo( Sound->Data ) : 0;
	FLOAT Period = IsWave ? Sound->Data.GetPeriod() : 0.f;
	union { FLOAT Float; DWORD Bits; } PeriodBits;
	PeriodBits.Float = Period;
	FEndianBulkHash LoopHash;
	if( IsWave && Wave.pSampleLoop )
		for( INT i=0; i<Wave.SampleLoopsNum; i++ )
			for( INT j=0; j<6; j++ )
				LoopHash.AddU32( ReadLE32((BYTE*)Wave.pSampleLoop + i*sizeof(FSampleLoop) + j*sizeof(DWORD)) );
	if( IsWave )
		Out.Logf( TEXT("BULK\tSOUND\t%s\t%s\t%i\t%08x\tWAVE\t%08x\t%i\t%i\t%i\t%i\t%i\t%08x\t%i\t%08x\t%08x"),
			Sound->GetPathName(), *Sound->FileType, Sound->Data.Num(), Hash.Get(),
			ReadLE32((BYTE*)Wave.pMasterSize), ReadLE16((BYTE*)Wave.pChannels), ReadLE16((BYTE*)Wave.pBitsPerSample),
			ReadLE32((BYTE*)Wave.pSamplesPerSec), ReadLE32((BYTE*)Wave.pAvgBytesPerSec), ReadLE16((BYTE*)Wave.pBlockAlign),
			ReadLE32((BYTE*)Wave.pWaveDataSize), Wave.SampleLoopsNum, LoopHash.Get(), PeriodBits.Bits );
	else
		Out.Logf( TEXT("BULK\tSOUND\t%s\t%s\t%i\t%08x\tNO_WAVE\t%08x"),
			Sound->GetPathName(), *Sound->FileType, Sound->Data.Num(), Hash.Get(), PeriodBits.Bits );
	Sound->Data.Unload();
}

static void DumpMusic( UMusic* Music, FOutputDevice& Out )
{
	Music->Data.Load();
	FEndianBulkHash Hash;
	if( Music->Data.Num() ) Hash.AddRaw( &Music->Data(0), Music->Data.Num() );
	Out.Logf( TEXT("BULK\tMUSIC\t%s\t%s\t%i\t%08x"), Music->GetPathName(), *Music->FileType, Music->Data.Num(), Hash.Get() );
	Music->Data.Unload();
}

UBOOL appDumpEngineBulkObject( UObject* Object, FOutputDevice& Out )
{
	if( UTexture* Texture = Cast<UTexture>(Object) ) DumpTexture( Texture, Out );
	else if( UPalette* Palette = Cast<UPalette>(Object) ) DumpPalette( Palette, Out );
	else if( UFont* Font = Cast<UFont>(Object) ) DumpFont( Font, Out );
	else if( ULodMesh* LodMeshObject = Cast<ULodMesh>(Object) ) DumpMesh( LodMeshObject, Out );
	else if( UMesh* MeshObject = Cast<UMesh>(Object) ) DumpMesh( MeshObject, Out );
	else if( UModel* Model = Cast<UModel>(Object) ) DumpModel( Model, Out );
	else if( UPolys* Polys = Cast<UPolys>(Object) ) DumpPolys( Polys, Out );
	else if( USound* Sound = Cast<USound>(Object) ) DumpSound( Sound, Out );
	else if( UMusic* Music = Cast<UMusic>(Object) ) DumpMusic( Music, Out );
	return 1;
}

