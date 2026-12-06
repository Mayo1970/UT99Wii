/*=============================================================================
    UnPhys.cpp: Simple physics and occlusion testing for editor
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.

	Revision history:
		* Created by Tim Sweeney
=============================================================================*/

#include "EnginePrivate.h"
#ifdef WII_PROFILE
#include "FWiiProfile.h"
#endif

#ifdef PLATFORM_WII
struct FWiiCollisionLeafCache
{
	INT CollisionBound;
	INT NumHulls;
	INT NumEdges;
	FBox Box;
	FPlane* Hulls;
	INT* Flags;
	INT* Items;
	FPlane* Edges;
};

#ifdef WII_PROFILE
static DWORD WiiCollisionLeafCacheBytes( const FWiiCollisionLeafCache* Cache )
{
	return sizeof(FWiiCollisionLeafCache)
		+ Cache->NumHulls * (sizeof(FPlane) + 2*sizeof(INT))
		+ Cache->NumEdges * sizeof(FPlane);
}
#endif

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static FPlane WiiMakeConvolutionPlane( const FPlane& Hull1, const FPlane& Hull2, const FVector& Axis )
{
	FVector I,D;
	FIntersectPlanes2( I, D, Hull1, Hull2 );
	FVector A = (Axis ^ D).UnsafeNormal();
	if( (Hull1 | A) < 0.0 )
		A *= -1.0;
	return FPlane(I,A);
}

static INT WiiCountConvolutionEdges( const FPlane* Hulls, const INT* Flags, INT NumHulls )
{
	INT NumEdges = 0;
	for( INT i=0; i<NumHulls; i++ )
	{
		for( INT j=0; j<i; j++ )
		{
			INT Or2 = Flags[i] | Flags[j];
			if( (Or2 & 0x03) == 0x03 )
			{
				FVector C1 = FVector(1,0,0)^Hulls[i];
				FVector C2 = FVector(1,0,0)^Hulls[j];
				if( (C1 | C2) > 0.001 ) ++NumEdges;
			}
			if( (Or2 & 0x0c) == 0x0c )
			{
				FVector C1 = FVector(0,1,0)^Hulls[i];
				FVector C2 = FVector(0,1,0)^Hulls[j];
				if( (C1 | C2) > 0.001 ) ++NumEdges;
			}
			if( (Or2 & 0x30) == 0x30 )
			{
				FVector C1 = FVector(0,0,1)^Hulls[i];
				FVector C2 = FVector(0,0,1)^Hulls[j];
				if( (C1 | C2) > 0.001 ) ++NumEdges;
			}
		}
	}
	return NumEdges;
}

static FWiiCollisionLeafCache* WiiBuildCollisionLeafCache( UModel& Model, INT NodeIndex )
{
	const FBspNode& Node = Model.Nodes(NodeIndex);
	INT CollisionBound = Node.iCollisionBound;
	const INT* HullNodes = &Model.LeafHulls(CollisionBound);
	FPlane LocalHulls[64];
	INT LocalFlags[64];
	INT LocalItems[64];
	INT NumHulls = 0;
	for( ; NumHulls<ARRAY_COUNT(LocalHulls) && HullNodes[NumHulls]!=INDEX_NONE; NumHulls++ )
	{
		FPlane& Hull = LocalHulls[NumHulls];
		Hull = Model.Nodes(HullNodes[NumHulls] & ~0x40000000).Plane;
		if( HullNodes[NumHulls] & 0x40000000 )
			Hull = Hull.Flip();
		LocalItems[NumHulls] = HullNodes[NumHulls] & ~0x40000000;
		LocalFlags[NumHulls]
		= 	((Hull.X < 0.0) ? 0x01 : (Hull.X > 0.0) ? 0x02 : 0)
		| 	((Hull.Y < 0.0) ? 0x04 : (Hull.Y > 0.0) ? 0x08 : 0)
		| 	((Hull.Z < 0.0) ? 0x10 : (Hull.Z > 0.0) ? 0x20 : 0);
	}
	INT NumEdges = WiiCountConvolutionEdges( LocalHulls, LocalFlags, NumHulls );
	DWORD AllocBytes = sizeof(FWiiCollisionLeafCache)
		+ NumHulls * (sizeof(FPlane) + 2*sizeof(INT))
		+ NumEdges * sizeof(FPlane);
	BYTE* Block = (BYTE*)appMalloc( AllocBytes, TEXT("WiiBspHullCache") );
	if( !Block )
		return NULL;
	FWiiCollisionLeafCache* Cache = (FWiiCollisionLeafCache*)Block;
	Cache->CollisionBound = CollisionBound;
	Cache->NumHulls = NumHulls;
	Cache->NumEdges = NumEdges;
	Cache->Box = FBox(0);
	BYTE* Data = Block + sizeof(FWiiCollisionLeafCache);
	Cache->Hulls = (FPlane*)Data;
	Data += NumHulls * sizeof(FPlane);
	Cache->Flags = (INT*)Data;
	Data += NumHulls * sizeof(INT);
	Cache->Items = (INT*)Data;
	Data += NumHulls * sizeof(INT);
	Cache->Edges = (FPlane*)Data;

	for( INT i=0; i<NumHulls; i++ )
	{
		Cache->Hulls[i] = LocalHulls[i];
		Cache->Flags[i] = LocalFlags[i];
		Cache->Items[i] = LocalItems[i];
	}
	const FLOAT* Temp = (FLOAT*)&Model.LeafHulls(CollisionBound + NumHulls + 1);
	Cache->Box.Min.X = Temp[0]; Cache->Box.Min.Y = Temp[1]; Cache->Box.Min.Z = Temp[2];
	Cache->Box.Max.X = Temp[3]; Cache->Box.Max.Y = Temp[4]; Cache->Box.Max.Z = Temp[5];

	INT EdgeIndex = 0;
	for( INT i=0; i<NumHulls; i++ )
	{
		for( INT j=0; j<i; j++ )
		{
			INT Or2 = Cache->Flags[i] | Cache->Flags[j];
#define WII_CACHE_EDGE(a,b,c,mask) \
			if( (Or2 & (mask)) == (mask) ) \
			{ \
				FVector C1 = FVector(a,b,c)^Cache->Hulls[i]; \
				FVector C2 = FVector(a,b,c)^Cache->Hulls[j]; \
				if( (C1 | C2) > 0.001 ) \
					Cache->Edges[EdgeIndex++] = WiiMakeConvolutionPlane( Cache->Hulls[i], Cache->Hulls[j], FVector(a,b,c) ); \
			}
			WII_CACHE_EDGE(1,0,0,0x03);
			WII_CACHE_EDGE(0,1,0,0x0c);
			WII_CACHE_EDGE(0,0,1,0x30);
#undef WII_CACHE_EDGE
		}
	}
	return Cache;
}
#endif

#ifdef PLATFORM_WII
void UModel::ClearWiiCollisionCache()
{
	if( WiiCollisionCache )
	{
		for( INT i=0; i<WiiCollisionCacheSlotCount; i++ )
			if( WiiCollisionCache[i] )
				appFree( WiiCollisionCache[i] );
		appFree( WiiCollisionCache );
	}
	WiiCollisionCache = NULL;
	WiiCollisionCacheSlotCount = 0;
#ifdef WII_PROFILE
	WiiCollisionCacheBytes = 0;
	WiiCollisionCacheLeaves = 0;
	WiiCollisionCacheHulls = 0;
	WiiCollisionCacheEdges = 0;
#endif
}

static FWiiCollisionLeafCache* WiiGetCollisionLeafCache( UModel& Model, INT NodeIndex )
{
	if( NodeIndex<0 || NodeIndex>=Model.Nodes.Num() )
		return NULL;
	INT CollisionBound = Model.Nodes(NodeIndex).iCollisionBound;
	if( CollisionBound<0 || CollisionBound>=Model.LeafHulls.Num() )
		return NULL;
	if( Model.WiiCollisionCache && Model.WiiCollisionCacheSlotCount!=Model.LeafHulls.Num() )
		Model.ClearWiiCollisionCache();
	if( !Model.WiiCollisionCache )
	{
		DWORD TableBytes = Model.LeafHulls.Num() * sizeof(FWiiCollisionLeafCache*);
		Model.WiiCollisionCache = (FWiiCollisionLeafCache**)appMalloc( TableBytes, TEXT("WiiBspHullCacheIndex") );
		if( !Model.WiiCollisionCache )
			return NULL;
		appMemzero( Model.WiiCollisionCache, TableBytes );
		Model.WiiCollisionCacheSlotCount = Model.LeafHulls.Num();
#ifdef WII_PROFILE
		Model.WiiCollisionCacheBytes = TableBytes;
#endif
	}
	FWiiCollisionLeafCache* Cache = Model.WiiCollisionCache[CollisionBound];
	if( Cache && Cache->CollisionBound!=CollisionBound )
	{
#ifdef WII_PROFILE
		Model.WiiCollisionCacheBytes -= WiiCollisionLeafCacheBytes(Cache);
		--Model.WiiCollisionCacheLeaves;
		Model.WiiCollisionCacheHulls -= Cache->NumHulls;
		Model.WiiCollisionCacheEdges -= Cache->NumEdges;
#endif
		appFree( Cache );
		Model.WiiCollisionCache[CollisionBound] = NULL;
		Cache = NULL;
	}
	if( !Cache )
	{
		Cache = WiiBuildCollisionLeafCache( Model, NodeIndex );
		if( Cache )
		{
			Model.WiiCollisionCache[CollisionBound] = Cache;
#ifdef WII_PROFILE
			Model.WiiCollisionCacheBytes += WiiCollisionLeafCacheBytes(Cache);
			++Model.WiiCollisionCacheLeaves;
			Model.WiiCollisionCacheHulls += Cache->NumHulls;
			Model.WiiCollisionCacheEdges += Cache->NumEdges;
#endif
		}
	}
	return Cache;
}
#endif

/*---------------------------------------------------------------------------------------
   Primitive bounding boxes.
---------------------------------------------------------------------------------------*/

//
// Get collision bounding box.
//
FBox UModel::GetCollisionBoundingBox( const AActor* Owner ) const
{
	guard(UModel::GetCollisionBoundingBox);
	return Owner ? BoundingBox.TransformBy(Owner->ToWorld()) : BoundingBox;
	unguard;
}

//
// Get render bounding box.
//
FBox UModel::GetRenderBoundingBox( const AActor* Owner, UBOOL Exact )
{
	guard(UModel::GetRenderBoundingBox);
	if( !Owner )
	{
		return BoundingBox;
	}
	else if( !Exact || !Polys )
	{
		return BoundingBox.TransformBy(Owner->ToWorld());
	}
	else
	{
		FCoords C(Owner->ToWorld());
		FBox B(0);
		for( int i=0; i<Polys->Element.Num(); i++ )
			for( int j=0; j<Polys->Element(i).NumVertices; j++ )
				B += Polys->Element(i).Vertex[j].TransformPointBy(C);
		return B;
	}
	unguard;
}

/*---------------------------------------------------------------------------------------
   Primitive BoxCheck support.
---------------------------------------------------------------------------------------*/

//
// Info used by all hull box collision routines.
//
struct FBoxCheckInfo
{
	// Hull flags.
	enum EConvolveFlags
	{
		CV_XM = 0x01,
		CV_XP = 0x02,
		CV_YM = 0x04,
		CV_YP = 0x08,
		CV_ZM = 0x10,
		CV_ZP = 0x20,
	};

	// Hull variables.
	FCheckResult&	Hit;
	UModel&			Model;
	AActor*			Owner;
	FCoords			Coords;
	FVector			Extent;
	#ifdef PLATFORM_WII
	FVector			ExpandedExtent;
	#endif
	DWORD			ExtraFlags;
	INT				NumHulls;
	FVector			LocalHit;
	FBox			Box;
	FLOAT			T0,T1;

	// Hull info.
#ifdef PLATFORM_WII
	FPlane			HullStorage[64];
	INT				FlagStorage[64];
	INT				ItemStorage[64];
	const FPlane*	Hulls;
	const INT*		Flags;
	const INT*		HullItems;
#else
	FPlane			Hulls[64];
	INT				Flags[64];
#endif
	const INT		*HullNodes;
#ifdef PLATFORM_WII
	FWiiCollisionLeafCache* CachedLeaf;
	UBOOL			UseWiiCache;
#endif

	// Constructor.
	FBoxCheckInfo
	(
		FCheckResult&	InHit,
		UModel&			InModel,
		AActor*			InOwner,
		FVector			InExtent,
		DWORD			InExtraFlags
#ifdef PLATFORM_WII
		, UBOOL			InUseWiiCache=1
#endif
	)
	:	Hit				(InHit)
	,	Model			(InModel)
	,	Owner			(InOwner)
	,	Coords			(Owner ? Owner->ToWorld() : GMath.UnitCoords)
	,	Extent			(InExtent)
#ifdef PLATFORM_WII
	,	ExpandedExtent	(InExtent*1.1)
#endif
	,	ExtraFlags		(InExtraFlags)
	,	Box				(0)
#ifdef PLATFORM_WII
	,	Hulls			(HullStorage)
	,	Flags			(FlagStorage)
	,	HullItems		(ItemStorage)
	,	CachedLeaf		(NULL)
	,	UseWiiCache		(InUseWiiCache)
#endif
	{}

	// Functions.
	void SetupHulls( const FBspNode& Node )
	{
		// Get nodes on this leaf's collision hull.
#ifdef PLATFORM_DREAMCAST
		HullNodes = &Model.LeafHulls( (INT)Node.iCollisionBound );
#else
		HullNodes = &Model.LeafHulls( Node.iCollisionBound );
#endif
#ifdef PLATFORM_WII
		for( NumHulls=0; HullNodes[NumHulls]!=INDEX_NONE && NumHulls<ARRAY_COUNT(HullStorage); NumHulls++ )
#else
		for( NumHulls=0; HullNodes[NumHulls]!=INDEX_NONE && NumHulls<ARRAY_COUNT(Hulls); NumHulls++ )
#endif
		{
#ifdef PLATFORM_WII
			FPlane& Hull = HullStorage[NumHulls];
#else
			FPlane& Hull = Hulls[NumHulls];
#endif
			Hull         = Model.Nodes(HullNodes[NumHulls] & ~0x40000000).Plane;
			if( Owner )
				Hull = Hull.TransformPlaneByOrtho( Coords );
			if( HullNodes[NumHulls] & 0x40000000 )
				Hull = Hull.Flip();
#ifdef PLATFORM_WII
			FlagStorage[NumHulls]
#else
			Flags[NumHulls]
#endif
			=	((Hull.X < 0.0) ? CV_XM : (Hull.X > 0.0) ? CV_XP : 0)
			|	((Hull.Y < 0.0) ? CV_YM : (Hull.Y > 0.0) ? CV_YP : 0)
			|	((Hull.Z < 0.0) ? CV_ZM : (Hull.Z > 0.0) ? CV_ZP : 0);
#ifdef PLATFORM_WII
			ItemStorage[NumHulls] = HullNodes[NumHulls] & ~0x40000000;
#endif
		}

		// Get precomputed maxima.
#ifdef PLATFORM_DREAMCAST
		const FLOAT *Temp = (FLOAT*)&Model.LeafHulls( (INT)Node.iCollisionBound + NumHulls + 1);
#else
		const FLOAT *Temp = (FLOAT*)&Model.LeafHulls( Node.iCollisionBound + NumHulls + 1);
#endif
		Box.Min.X = Temp[0]; Box.Min.Y = Temp[1]; Box.Min.Z = Temp[2];
		Box.Max.X = Temp[3]; Box.Max.Y = Temp[4]; Box.Max.Z = Temp[5];
	}
#ifdef PLATFORM_WII
	void SetupHulls( const FBspNode& Node, INT NodeIndex )
	{
		CachedLeaf = NULL;
		if( !Owner && UseWiiCache )
			CachedLeaf = WiiGetCollisionLeafCache( Model, NodeIndex );
		if( CachedLeaf )
		{
			NumHulls = CachedLeaf->NumHulls;
			Hulls = CachedLeaf->Hulls;
			Flags = CachedLeaf->Flags;
			HullItems = CachedLeaf->Items;
			HullNodes = NULL;
			Box = CachedLeaf->Box;
		}
		else
		{
			Hulls = HullStorage;
			Flags = FlagStorage;
			HullItems = ItemStorage;
			SetupHulls( Node );
		}
	}
#endif
	/*void NewSetupHulls( const FBspNode& Node )
	{
		FVert* Verts = &Model->Verts->Element( Node.iVertPool );
		for( INT i=0; i<Node.NumVertices; i++ )
		{
			FVector& Point = Model->Points( Verts[i].iVertex );
			Box += Point;
		}
	}*/
};

// Hull edge convolution macro.
#define CONVOLVE_EDGE(a,b,c,mask) \
{ \
	if( (Or2 & (mask)) == (mask) ) \
	{ \
		FVector C1 = FVector(a,b,c)^Hulls[i]; \
		FVector C2 = FVector(a,b,c)^Hulls[j]; \
		if( (C1 | C2) > 0.001 ) \
		{ \
			FVector I,D;\
			FIntersectPlanes2( I, D, Hulls[i], Hulls[j] ); \
			FVector A = (FVector(a,b,c) ^ D).UnsafeNormal(); \
			if( (Hulls[i] | A) < 0.0 ) \
				A *= -1.0; \
			if( !ClipTo( FPlane(I,A), INDEX_NONE ) ) \
				goto NoBlock; \
		} \
	} \
}

// Collision primitive clipper.
#define CLIP_COLLISION_PRIMITIVE \
{ \
	guardSlow(CLIP_COLLISION_PRIMITIVE); \
	/* Check collision against hull planes. */ \
	FVector Hit=FVector(0,0,0); \
	for( int i=0; i<NumHulls; i++ ) \
		if( !ClipTo( Hulls[i], HullNodes[i] & ~0x40000000) ) \
			goto NoBlock; \
	\
	/* Check collision against hull extent, minus small epsilon so flat hit nodes are identified. */ \
	if( !Owner ) \
		if \
		(   !ClipTo( FPlane( 0.0, 0.0,-1.0,0.1-Box.Min.Z), INDEX_NONE ) \
		||	!ClipTo( FPlane( 0.0, 0.0,+1.0,Box.Max.Z+0.1), INDEX_NONE ) \
		||	!ClipTo( FPlane(-1.0, 0.0, 0.0,0.1-Box.Min.X), INDEX_NONE ) \
		||	!ClipTo( FPlane(+1.0, 0.0, 0.0,Box.Max.X-0.1), INDEX_NONE ) \
		||  !ClipTo( FPlane( 0.0,-1.0, 0.0,0.1-Box.Min.Y), INDEX_NONE ) \
		||	!ClipTo( FPlane( 0.0,+1.0, 0.0,Box.Max.Y-0.1), INDEX_NONE ) ) \
			goto NoBlock; \
	\
	/* Check collision against hull edges. */ \
	for( INT i=0; i<NumHulls; i++ ) \
	{ \
		for( int j=0; j<i; j++ ) \
		{ \
			/* Convolve with edge. */ \
			INT Or2 = Flags[i] | Flags[j]; \
			CONVOLVE_EDGE(1,0,0,CV_XM|CV_XP); \
			CONVOLVE_EDGE(0,1,0,CV_YM|CV_YP); \
			CONVOLVE_EDGE(0,0,1,CV_ZM|CV_ZP); \
		} \
	} \
	unguardSlow; \
}

#ifdef PLATFORM_WII
#define CLIP_WII_CACHED_PRIMITIVE \
{ \
	guardSlow(CLIP_WII_CACHED_PRIMITIVE); \
	for( INT i=0; i<NumHulls; i++ ) \
		if( !ClipTo( Hulls[i], HullItems[i] ) ) \
			goto NoBlock; \
	if \
	(   !ClipTo( FPlane( 0.0, 0.0,-1.0,0.1-Box.Min.Z), INDEX_NONE ) \
	||	!ClipTo( FPlane( 0.0, 0.0,+1.0,Box.Max.Z+0.1), INDEX_NONE ) \
	||	!ClipTo( FPlane(-1.0, 0.0, 0.0,0.1-Box.Min.X), INDEX_NONE ) \
	||	!ClipTo( FPlane(+1.0, 0.0, 0.0,Box.Max.X-0.1), INDEX_NONE ) \
	||  !ClipTo( FPlane( 0.0,-1.0, 0.0,0.1-Box.Min.Y), INDEX_NONE ) \
	||	!ClipTo( FPlane( 0.0,+1.0, 0.0,Box.Max.Y-0.1), INDEX_NONE ) ) \
		goto NoBlock; \
	for( INT i=0; i<CachedLeaf->NumEdges; i++ ) \
		if( !ClipTo( CachedLeaf->Edges[i], INDEX_NONE ) ) \
			goto NoBlock; \
	unguardSlow; \
}
#endif

#ifdef UT99WII_TRACE_VERIFY
static DWORD GWiiTraceVerifyTraces = 0;
static DWORD GWiiTraceVerifyPointChecks = 0;
static DWORD GWiiTraceVerifyMismatches = 0;
static UBOOL GWiiTraceVerifyPrinted = 0;

static DWORD WiiTraceFloatBits( FLOAT Value )
{
	return *(DWORD*)&Value;
}

static UBOOL WiiTraceResultsEqual( UBOOL ResultA, const FCheckResult& A, UBOOL ResultB, const FCheckResult& B )
{
	return ResultA==ResultB
		&& WiiTraceFloatBits(A.Time)==WiiTraceFloatBits(B.Time)
		&& WiiTraceFloatBits(A.Normal.X)==WiiTraceFloatBits(B.Normal.X)
		&& WiiTraceFloatBits(A.Normal.Y)==WiiTraceFloatBits(B.Normal.Y)
		&& WiiTraceFloatBits(A.Normal.Z)==WiiTraceFloatBits(B.Normal.Z)
		&& WiiTraceFloatBits(A.Location.X)==WiiTraceFloatBits(B.Location.X)
		&& WiiTraceFloatBits(A.Location.Y)==WiiTraceFloatBits(B.Location.Y)
		&& WiiTraceFloatBits(A.Location.Z)==WiiTraceFloatBits(B.Location.Z)
		&& A.Item==B.Item;
}

static void WiiTraceVerifyPoint( FVector Point, FVector Extent, UBOOL ReferenceResult, const FCheckResult& Reference,
	UBOOL CachedResult, const FCheckResult& Cached )
{
	++GWiiTraceVerifyPointChecks;
	if( WiiTraceResultsEqual( ReferenceResult, Reference, CachedResult, Cached ) )
		return;
	++GWiiTraceVerifyMismatches;
	if( GWiiTraceVerifyMismatches<=4 )
		debugf( TEXT("TRACEVERIFY mismatch kind=pcheck point=(%.9g,%.9g,%.9g) extent=(%.9g,%.9g,%.9g) ret=%d/%d time=%08x/%08x normal=%08x,%08x,%08x/%08x,%08x,%08x location=%08x,%08x,%08x/%08x,%08x,%08x item=%d/%d"),
			Point.X, Point.Y, Point.Z, Extent.X, Extent.Y, Extent.Z, ReferenceResult, CachedResult,
			WiiTraceFloatBits(Reference.Time), WiiTraceFloatBits(Cached.Time),
			WiiTraceFloatBits(Reference.Normal.X), WiiTraceFloatBits(Reference.Normal.Y), WiiTraceFloatBits(Reference.Normal.Z),
			WiiTraceFloatBits(Cached.Normal.X), WiiTraceFloatBits(Cached.Normal.Y), WiiTraceFloatBits(Cached.Normal.Z),
			WiiTraceFloatBits(Reference.Location.X), WiiTraceFloatBits(Reference.Location.Y), WiiTraceFloatBits(Reference.Location.Z),
			WiiTraceFloatBits(Cached.Location.X), WiiTraceFloatBits(Cached.Location.Y), WiiTraceFloatBits(Cached.Location.Z),
			Reference.Item, Cached.Item );
}

static void WiiTraceVerifyLine( FVector End, FVector Start, FVector Extent, UBOOL ReferenceResult, const FCheckResult& Reference,
	UBOOL CachedResult, const FCheckResult& Cached )
{
	++GWiiTraceVerifyTraces;
	if( WiiTraceResultsEqual( ReferenceResult, Reference, CachedResult, Cached ) )
		return;
	++GWiiTraceVerifyMismatches;
	if( GWiiTraceVerifyMismatches<=4 )
		debugf( TEXT("TRACEVERIFY mismatch kind=trace end=(%.9g,%.9g,%.9g) start=(%.9g,%.9g,%.9g) extent=(%.9g,%.9g,%.9g) ret=%d/%d time=%08x/%08x normal=%08x,%08x,%08x/%08x,%08x,%08x location=%08x,%08x,%08x/%08x,%08x,%08x item=%d/%d"),
			End.X, End.Y, End.Z, Start.X, Start.Y, Start.Z, Extent.X, Extent.Y, Extent.Z, ReferenceResult, CachedResult,
			WiiTraceFloatBits(Reference.Time), WiiTraceFloatBits(Cached.Time),
			WiiTraceFloatBits(Reference.Normal.X), WiiTraceFloatBits(Reference.Normal.Y), WiiTraceFloatBits(Reference.Normal.Z),
			WiiTraceFloatBits(Cached.Normal.X), WiiTraceFloatBits(Cached.Normal.Y), WiiTraceFloatBits(Cached.Normal.Z),
			WiiTraceFloatBits(Reference.Location.X), WiiTraceFloatBits(Reference.Location.Y), WiiTraceFloatBits(Reference.Location.Z),
			WiiTraceFloatBits(Cached.Location.X), WiiTraceFloatBits(Cached.Location.Y), WiiTraceFloatBits(Cached.Location.Z),
			Reference.Item, Cached.Item );
}

void WiiTraceVerifyPrintSummary()
{
	if( GWiiTraceVerifyPrinted )
		return;
	debugf( TEXT("TRACEVERIFY traces=%u pchecks=%u mismatches=%u"),
		GWiiTraceVerifyTraces, GWiiTraceVerifyPointChecks, GWiiTraceVerifyMismatches );
	GWiiTraceVerifyPrinted = 1;
}

uint32_t WiiTraceVerifyMismatchCount()
{
	return GWiiTraceVerifyMismatches;
}
#endif

/*---------------------------------------------------------------------------------------
   Primitive PointCheck.
---------------------------------------------------------------------------------------*/

//
// Box check worker class.
//
struct FBoxPointCheckInfo : public FBoxCheckInfo
{
	// Variables.
	const FVector		Point;
	FLOAT				BestDist;

	// Constructor.
	FBoxPointCheckInfo
	(
		FCheckResult		&InHit,
		UModel				&InModel,
		AActor*				InOwner,
		FVector				InPoint,
		FVector				InExtent,
		FLOAT				InExtraFlags
#ifdef PLATFORM_WII
		, UBOOL				InUseWiiCache=1
#endif
	)
:	FBoxCheckInfo	    (InHit, InModel, InOwner, InExtent, InExtraFlags
#ifdef PLATFORM_WII
	,	InUseWiiCache
#endif
	)
	,	BestDist			(100000)
	,	Point				(InPoint)
	{}

	// Functions.
	UBOOL ClipTo( const FPlane& Hull, INT Item )
	{
		FLOAT Push = FBoxPushOut( Hull, Extent );
		FLOAT Dist = Hull.PlaneDot( Point );
		if( Dist>0 && Dist<BestDist && Dist<Push )
		{
			BestDist      = Dist;
			Hit.Location  = Point + 1.02 * Hull * (Push - Dist);
			Hit.Normal    = Hull;
			Hit.Actor     = Owner;
			Hit.Primitive = &Model;
			Hit.Item      = Item;
			Hit.Time      = 0.0;
		}
		return Dist < Push;
	}
	UBOOL BoxPointCheck( INT iParent, INT iNode, UBOOL Outside )
	{
#ifdef PLATFORM_WII
		if( !Owner && UseWiiCache )
			return BoxPointCheckLevel( iParent, iNode, Outside );
#endif
		UBOOL Result = 1;
		while( iNode != INDEX_NONE )
		{
			// Compute distance between start and end points and this node's plane.
			const  FBspNode& Node = Model.Nodes( iNode );
			FPlane Plane          = Owner ? Node.Plane.TransformPlaneByOrtho(Coords) : Node.Plane;
			FLOAT  PushOut        = FBoxPushOut   ( Plane, Extent * 1.1 );
			FLOAT  Dist           = Plane.PlaneDot( Point );

			// Recurse with front.
			if( Dist > -PushOut )
#ifdef PLATFORM_DREAMCAST
			if( !BoxPointCheck( iNode, (INT)Node.iFront, Outside || Node.IsCsg(ExtraFlags) ) )
#else
			if( !BoxPointCheck( iNode, Node.iFront, Outside || Node.IsCsg(ExtraFlags) ) )
#endif
					Result = 0;

			// Loop with back.
			iParent = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode   = (INT)Node.iBack;
#else
			iNode   = Node.iBack;
#endif
			Outside = Outside && !Node.IsCsg(ExtraFlags);
			if( Dist > PushOut )
				goto NoBlock;
		}
#ifdef PLATFORM_DREAMCAST
		if( !Outside && (INT)Model.Nodes(iParent).iCollisionBound!=INDEX_NONE )
#else
		if( !Outside && Model.Nodes(iParent).iCollisionBound!=INDEX_NONE )
#endif
		{
#if 0
			while( iParent != INDEX_NONE )
			{
				FBspNode& Parent = Model->Nodes->Element(iParent);
				NewSetupHulls( Parent );
				CLIP_COLLISION_PRIMITIVE;
				iParent = Parent.iPlane;
			}
#else
			// Reached a solid leaf, so setup hulls and clip it.
			SetupHulls(Model.Nodes(iParent));
			CLIP_COLLISION_PRIMITIVE;
#endif
			// We hit.
			Result = 0;
		}
		NoBlock:;
		return Result;
	}
#ifdef PLATFORM_WII
	UBOOL BoxPointCheckLevel( INT iParent, INT iNode, UBOOL Outside )
	{
		UBOOL Result = 1;
		while( iNode != INDEX_NONE )
		{
			const FBspNode& Node = Model.Nodes(iNode);
			FPlane Plane = Node.Plane;
			FLOAT PushOut = FBoxPushOut( Plane, ExpandedExtent );
			FLOAT Dist = Plane.PlaneDot( Point );
			if( Dist > -PushOut )
#ifdef PLATFORM_DREAMCAST
			if( !BoxPointCheckLevel( iNode, (INT)Node.iFront, Outside || Node.IsCsg(ExtraFlags) ) )
#else
			if( !BoxPointCheckLevel( iNode, Node.iFront, Outside || Node.IsCsg(ExtraFlags) ) )
#endif
				Result = 0;
			iParent = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode = (INT)Node.iBack;
#else
			iNode = Node.iBack;
#endif
			Outside = Outside && !Node.IsCsg(ExtraFlags);
			if( Dist > PushOut )
				goto NoBlock;
		}
#ifdef PLATFORM_DREAMCAST
		if( !Outside && (INT)Model.Nodes(iParent).iCollisionBound!=INDEX_NONE )
#else
		if( !Outside && Model.Nodes(iParent).iCollisionBound!=INDEX_NONE )
#endif
		{
			SetupHulls( Model.Nodes(iParent), iParent );
			if( CachedLeaf )
			{ CLIP_WII_CACHED_PRIMITIVE; }
			else
			{ CLIP_COLLISION_PRIMITIVE; }
			Result = 0;
		}
		NoBlock:;
		return Result;
	}
#endif
};

//
// See if a box with the specified collision info fits at Point.
//
// If it doesn't fit, returns 0 and sets SuggestedOutVector to a suggested
// vector which might move the point out of the surface it's colliding with.
// SuggestedOutVector is a good guess but it's not guaranteed to be correct.
//
// If it fits, returns 1.
//
UBOOL UModel::PointCheck
(
	FCheckResult&	Hit,
	AActor*			Owner,
	FVector			Location,
	FVector			Extent,
	DWORD           ExtraNodeFlags
)
{
	guard(UModel::PointCheck);

	// Perform the check.
	Hit.Normal    = FVector(0,0,0);
	Hit.Location  = Location;
	Hit.Primitive = this;
	Hit.Actor     = Owner;
	Hit.Time      = 0.0;
	UBOOL Outside = RootOutside;
	if( Nodes.Num() )
	{
		if( Extent != FVector(0,0,0) )
		{
		#ifdef WII_PROFILE
			++G_WiiProfile.BoxPointChecks;
		#endif
			// Perform expensive box convolution check.
		#ifdef UT99WII_TRACE_VERIFY
			if( !Owner )
			{
				FCheckResult ReferenceHit = Hit;
				FCheckResult CachedHit = Hit;
				FBoxPointCheckInfo ReferenceCheck( ReferenceHit, *this, Owner, Location, Extent, ExtraNodeFlags, 0 );
				FBoxPointCheckInfo CachedCheck( CachedHit, *this, Owner, Location, Extent, ExtraNodeFlags, 1 );
				UBOOL ReferenceOutside = ReferenceCheck.BoxPointCheck( 0, 0, Outside );
				UBOOL CachedOutside = CachedCheck.BoxPointCheck( 0, 0, Outside );
				WiiTraceVerifyPoint( Location, Extent, ReferenceOutside, ReferenceHit, CachedOutside, CachedHit );
				Hit = CachedHit;
				Outside = CachedOutside;
			}
			else
		#endif
			{
			FBoxPointCheckInfo Check( Hit, *this, Owner, Location, Extent, ExtraNodeFlags );
			Outside = Check.BoxPointCheck( 0, 0, Outside );
			}
			check(Hit.Actor==Owner);
		}
		else
		{
			// Perform simple point check.
			INT iPrevNode = INDEX_NONE, iNode=0;
			UBOOL IsFront=0;
			FCoords Coords = Owner ? Owner->ToWorld() : GMath.UnitCoords;
			do
			{
				iPrevNode = iNode;
				const FBspNode& Node = Nodes(iNode);
				IsFront = Node.Plane.TransformPlaneByOrtho(Coords).PlaneDot(Location) > 0.0;
				Outside = Node.ChildOutside( IsFront, Outside );
#ifdef PLATFORM_DREAMCAST
				iNode   = (INT)Node.iChild[IsFront];
#else
				iNode   = Node.iChild[IsFront];
#endif
			} while( iNode != INDEX_NONE );
			Hit.Item = iPrevNode*2 + IsFront;
		}
	}
	return Outside;
	unguard;
}

/*---------------------------------------------------------------------------------------
   Fast line check.
---------------------------------------------------------------------------------------*/

// Fast line check.
FBspNode* GLineCheckNodes;
static BYTE LineCheckInner( INT iNode, FVector End, FVector Start, BYTE Outside )
{
	while( iNode != INDEX_NONE )
	{
		const FBspNode&	Node = GLineCheckNodes[iNode];
		FLOAT Dist1	         = Node.Plane.PlaneDot(Start);
		FLOAT Dist2	         = Node.Plane.PlaneDot(End  );
		BYTE  NotCsg         = Node.NodeFlags & NF_NotCsg;
		INT   G1             = *(INT*)&Dist1 >= 0;
		INT   G2             = *(INT*)&Dist2 >= 0;
		if( G1!=G2 )
		{
			FVector Middle;
			FLOAT Alpha = Dist1/(Dist1-Dist2);
			Middle.X    = Start.X + (End.X-Start.X) * Alpha;
			Middle.Y    = Start.Y + (End.Y-Start.Y) * Alpha;
			Middle.Z    = Start.Z + (End.Z-Start.Z) * Alpha;
			if( !LineCheckInner(Node.iChild[G2],Middle,End,G2^((G2^Outside) & NotCsg)) )
				return 0;
			End = Middle;
		}
		Outside = G1^((G1^Outside)&NotCsg);
		iNode   = Node.iChild[G1];
	}
	return Outside;
}
BYTE UModel::FastLineCheck( FVector End, FVector Start )
{
	guard(UModel::FastLineCheck);
	GLineCheckNodes = &Nodes(0);
	return Nodes.Num() ? LineCheckInner(0,End,Start,RootOutside) : RootOutside;
	unguard;
}

/*---------------------------------------------------------------------------------------
   LineCheck support.
---------------------------------------------------------------------------------------*/

//
// Recursive minion of UModel::LineCheck.
//
UBOOL GOutOfCorner;
UBOOL LineCheck
(
	FCheckResult&	Hit,
	UModel&			Model,
	const FCoords*	Coords,
	INT  			iHit,
	INT				iNode,
	FVector			End, 
	FVector			Start,
	UBOOL			Outside,
	DWORD			InNodeFlags
)
{
	guardSlow(LineCheck);
	while( iNode != INDEX_NONE )
	{
		const FBspNode*	Node = &Model.Nodes(iNode);

		// Check side-of-plane for both points.
		FLOAT Dist1	= Coords ? Node->Plane.TransformPlaneByOrtho(*Coords).PlaneDot(Start) : Node->Plane.PlaneDot(Start);
		FLOAT Dist2	= Coords ? Node->Plane.TransformPlaneByOrtho(*Coords).PlaneDot(End)   : Node->Plane.PlaneDot(End);

		// Classify line based on both distances.
		if( Dist1 > -0.001 && Dist2 > -0.001 )
		{
			// Both points are in front.
			Outside |= Node->IsCsg(InNodeFlags & ~NF_BrightCorners);
#ifdef PLATFORM_DREAMCAST
			iNode    = (INT)Node->iFront;
#else
			iNode    = Node->iFront;
#endif
		}
		else if( Dist1 < 0.001 && Dist2 < 0.001 )
		{
			// Both points are in back.
			Outside &= !Node->IsCsg(InNodeFlags & ~NF_BrightCorners);
#ifdef PLATFORM_DREAMCAST
			iNode    = (INT)Node->iBack;
#else
			iNode    = Node->iBack;
#endif
		}
		else
		{
			// Line is split and guranteed to be non-parallel to plane, so TimeDenominator != 0.
			FVector Middle     = Start + (Start-End) * (Dist1/(Dist2-Dist1));
			INT     FrontFirst = Dist1 > 0.0;

			// Recurse with front part.
			if( !LineCheck( Hit, Model, Coords, iHit, Node->iChild[FrontFirst], Middle, Start, Node->ChildOutside(FrontFirst,Outside,InNodeFlags), InNodeFlags ) )
				return 0;

			// Loop with back part.
			Outside = Node->ChildOutside( 1-FrontFirst, Outside, InNodeFlags );
			iHit    = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode   = (INT)Node->iChild[1-FrontFirst];
#else
			iNode   = Node->iChild[1-FrontFirst];
#endif
			Start   = Middle;
		}
	}
	if( !Outside )
	{
		// We have encountered the first collision.
		if( GOutOfCorner || !(InNodeFlags&NF_BrightCorners) )
		{
			Hit.Location  = Start;
			Hit.Normal    = Model.Nodes(iHit).Plane;
			Hit.Primitive = &Model;
			Hit.Item      = iHit;		
		}
		else Outside=1;
	}
	else GOutOfCorner=1;
	return Outside;
	unguardSlow;
}

/*---------------------------------------------------------------------------------------
   Primitive LineCheck.
---------------------------------------------------------------------------------------*/

//
// Tracing worker class.
//
struct FBoxLineCheckInfo : public FBoxCheckInfo
{
	// Variables.
	const FVector		End;
	const FVector		Start;
	FVector				Vector;
	FLOAT				Dist;
	UBOOL				DidHit;

	// Constructor.
	FBoxLineCheckInfo
	(
		FCheckResult&	Hit,
		UModel&			InModel,
		AActor*			InOwner,
		FVector			InEnd,
		FVector			InStart,
		FVector			InExtent,
		DWORD			InExtraFlags
#ifdef PLATFORM_WII
		, UBOOL			InUseWiiCache=1
#endif
	)
:	FBoxCheckInfo	(Hit, InModel, InOwner, InExtent, InExtraFlags
#ifdef PLATFORM_WII
	,	InUseWiiCache
#endif
	)
	,	End				(InEnd)
	,	Start			(InStart)
	,	Vector			(InEnd-InStart)
	,	Dist			(Vector.Size())
	,	DidHit			(0)
	{}

	// Tracer.
	UBOOL ClipTo( const FPlane& Hull, INT Item )
	{
		guardSlow(ClipTo);
		FLOAT PushOut = FBoxPushOut( Hull, Extent );
		FLOAT D0      = Hull.PlaneDot(Start);
		FLOAT D1      = Hull.PlaneDot(End);

		FLOAT AdjD0 = D0-PushOut;
		if( D0>D1 && AdjD0>=-PushOut && AdjD0<0 )
			AdjD0 = 0.0;

		FLOAT T = (AdjD0)/(D0-D1);

		if     ( (D0-D1) < -0.00001       )	{ if( T < T1 ) { T1 = T; }                  }
		else if( (D0-D1) > +0.00001       ) { if( T > T0 ) { T0 = T; LocalHit = Hull; } }
		else if( D0>PushOut && D1>PushOut ) { return 0;                                 }

		return T0 < T1;
		unguardSlow;
	}
	void BoxLineCheck( INT iParent, INT iNode, UBOOL IsFront, UBOOL Outside )
	{
#ifdef PLATFORM_WII
		if( !Owner && UseWiiCache )
		{
			BoxLineCheckLevel( iParent, iNode, IsFront, Outside );
			return;
		}
#endif
		guardSlow(BoxLineCheck);
		while( iNode != INDEX_NONE )
		{
			// Compute distance between start and end points and this node's plane.
			const FBspNode& Node       = Model.Nodes(iNode);
			FPlane          Plane      = Owner ? Node.Plane.TransformPlaneByOrtho(Coords) : Node.Plane;
			FLOAT           D0         = Plane.PlaneDot(Start);
			FLOAT           D1         = Plane.PlaneDot(End);
			FLOAT           PushOut    = FBoxPushOut( Plane, Extent *1.1 );
			UBOOL           Use[2]     = {D0<=PushOut || D1<=PushOut, D0>=-PushOut || D1>=-PushOut};
			UBOOL           FrontFirst = D0 >= D1;

			// Traverse down nearest side then furthest side.
#ifdef PLATFORM_DREAMCAST
			BoxLineCheck( iNode, (INT)Node.iChild[FrontFirst], FrontFirst, Node.ChildOutside(FrontFirst, Outside) );
#else
			BoxLineCheck( iNode, Node.iChild[FrontFirst], FrontFirst, Node.ChildOutside(FrontFirst, Outside) );
#endif
			if( !Use[1-FrontFirst] )
				return;

			iParent = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode   = (INT)Node.iChild[ 1-FrontFirst ];
#else
			iNode   = Node.iChild[ 1-FrontFirst ];
#endif
			Outside = Node.ChildOutside( 1-FrontFirst, Outside );
			IsFront = !FrontFirst;
		}
		const FBspNode& Parent = Model.Nodes(iParent);
#ifdef PLATFORM_DREAMCAST
		if( Outside==0 && (INT)Parent.iCollisionBound!=INDEX_NONE )
#else
		if( Outside==0 && Parent.iCollisionBound!=INDEX_NONE )
#endif
		{
			// Init.
			SetupHulls(Parent);
			T0       = -1.0; 
			T1       = Hit.Time;
			LocalHit = FVector(0,0,0);

			// Perform collision clipping.
			CLIP_COLLISION_PRIMITIVE;

			// See if we hit.
			if( T0>-1.0 && T0<T1 && T1>0.0 )
			{
				Hit.Time	  = T0;
				Hit.Normal	  = LocalHit;
				Hit.Actor     = Owner;
				Hit.Primitive = &Model;
				DidHit        = 1;
			}
			NoBlock:;
		}
		unguardSlow;
	}
#ifdef PLATFORM_WII
	void BoxLineCheckLevel( INT iParent, INT iNode, UBOOL IsFront, UBOOL Outside )
	{
		while( iNode != INDEX_NONE )
		{
			const FBspNode& Node = Model.Nodes(iNode);
			FPlane Plane = Node.Plane;
			FLOAT D0 = Plane.PlaneDot(Start);
			FLOAT D1 = Plane.PlaneDot(End);
			FLOAT PushOut = FBoxPushOut( Plane, ExpandedExtent );
			UBOOL Use[2] = {D0<=PushOut || D1<=PushOut, D0>=-PushOut || D1>=-PushOut};
			UBOOL FrontFirst = D0 >= D1;
			// Upstream also walks the near side when the box stays beyond PushOut on the far side.
			if( Use[FrontFirst] )
				BoxLineCheckLevel( iNode, Node.iChild[FrontFirst], FrontFirst, Node.ChildOutside(FrontFirst, Outside) );
			if( !Use[1-FrontFirst] )
				return;
			iParent = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode = (INT)Node.iChild[1-FrontFirst];
#else
			iNode = Node.iChild[1-FrontFirst];
#endif
			Outside = Node.ChildOutside(1-FrontFirst, Outside);
			IsFront = !FrontFirst;
		}
		const FBspNode& Parent = Model.Nodes(iParent);
#ifdef PLATFORM_DREAMCAST
		if( Outside==0 && (INT)Parent.iCollisionBound!=INDEX_NONE )
#else
		if( Outside==0 && Parent.iCollisionBound!=INDEX_NONE )
#endif
		{
			SetupHulls( Parent, iParent );
			T0 = -1.0;
			T1 = Hit.Time;
			LocalHit = FVector(0,0,0);
			if( CachedLeaf )
			{ CLIP_WII_CACHED_PRIMITIVE; }
			else
			{ CLIP_COLLISION_PRIMITIVE; }
			if( T0>-1.0 && T0<T1 && T1>0.0 )
			{
				Hit.Time = T0;
				Hit.Normal = LocalHit;
				Hit.Actor = Owner;
				Hit.Primitive = &Model;
				DidHit = 1;
			}
			NoBlock:;
		}
	}
#endif
};

//
// Try moving a collision box from Start to End and see what it collides
// with. Returns 1 if unblocked, 0 if blocked.
//
// Note: This function assumes that Start is a valid starting point which
// is not stuck in solid space (i.e. CollisionPointCheck(Start)=1). If Start is
// stuck in solid space, the returned time will be meaningless.
//
UBOOL UModel::LineCheck
(
	FCheckResult&	Hit,
	AActor*			Owner,
	FVector			End,
	FVector			Start,
	FVector			Extent,
	DWORD           ExtraNodeFlags
)
{
	guard(UModel::LineCheck);

	// Perform the trace.
	if( Nodes.Num() )
	{
		if( Extent == FVector(0,0,0) )
		{
			// Perform simple line trace.
			GOutOfCorner = 0;
			UBOOL Outside = 0;
			if( Owner )
			{
				FCoords C = Owner->ToWorld();
				Outside = ::LineCheck( Hit, *this, &C, 0, 0, End, Start, RootOutside, ExtraNodeFlags );
			}
			else Outside = ::LineCheck( Hit, *this, NULL, 0, 0, End, Start, RootOutside, ExtraNodeFlags );
			if( !Outside )
			{
				FVector V       = End-Start;
				Hit.Time        = ((Hit.Location-Start)|V)/(V|V);
				Hit.Time		= Clamp( Hit.Time - 0.5f / V.Size(), 0.f, 1.f );
				Hit.Location	= Start + V * Hit.Time;
				Hit.Actor		= Owner;
				if ( Owner )
					Hit.Normal = Hit.Normal.TransformVectorBy(Owner->ToWorld());
			}
			return Outside;	
		}
		else
		{
		#ifdef WII_PROFILE
			++G_WiiProfile.BoxTraces;
		#endif
			// Perform expensive box convolution trace.
			Hit.Time = 2.0;
		#ifdef UT99WII_TRACE_VERIFY
			if( !Owner )
			{
				FCheckResult ReferenceHit = Hit;
				FCheckResult CachedHit = Hit;
				FBoxLineCheckInfo ReferenceTrace( ReferenceHit, *this, Owner, End, Start, Extent, ExtraNodeFlags, 0 );
				ReferenceTrace.BoxLineCheck( 0, 0, 0, RootOutside );
				UBOOL ReferenceResult = 1;
				if( ReferenceTrace.DidHit )
				{
					ReferenceHit.Time = Clamp( ReferenceHit.Time - ::Max(0.1f, 0.1f/ReferenceTrace.Dist), 0.f, 1.f );
					ReferenceHit.Location = Start + (End-Start) * ReferenceHit.Time;
					ReferenceResult = ReferenceHit.Time==1.0;
				}
				FBoxLineCheckInfo CachedTrace( CachedHit, *this, Owner, End, Start, Extent, ExtraNodeFlags, 1 );
				CachedTrace.BoxLineCheck( 0, 0, 0, RootOutside );
				UBOOL CachedResult = 1;
				if( CachedTrace.DidHit )
				{
					CachedHit.Time = Clamp( CachedHit.Time - ::Max(0.1f, 0.1f/CachedTrace.Dist), 0.f, 1.f );
					CachedHit.Location = Start + (End-Start) * CachedHit.Time;
					CachedResult = CachedHit.Time==1.0;
				}
				WiiTraceVerifyLine( End, Start, Extent, ReferenceResult, ReferenceHit, CachedResult, CachedHit );
				Hit = CachedHit;
				return CachedResult;
			}
		#endif
			FBoxLineCheckInfo Trace( Hit, *this, Owner, End, Start, Extent, ExtraNodeFlags );
			Trace.BoxLineCheck( 0, 0, 0, RootOutside );

			// Truncate by the greater of 10% or 0.1 world units.
			if( Trace.DidHit )
			{
				Hit.Time      = Clamp( Hit.Time - ::Max(0.1f, 0.1f/Trace.Dist),0.f, 1.f );
				Hit.Location  = Start + (End-Start) * Hit.Time;
				return Hit.Time==1.0;
			}
			else return 1;
		}
	}
	else return RootOutside;
	unguard;
}

/*---------------------------------------------------------------------------------------
   Region determination.
---------------------------------------------------------------------------------------*/

//
// Figure out which zone a point is in, and return it.  A value of
// zero indicates that the point doesn't fall into any zone.
//
FPointRegion UModel::PointRegion( AZoneInfo* Zone, FVector Location ) const
{
	guard(UModel::PointRegion);
	check(Zone!=NULL);

	FPointRegion Result( Zone, INDEX_NONE, 0 );
	if( Nodes.Num() ) 
	{
		UBOOL Outside=RootOutside, IsFront=0;
		INT iNode=0, iParent=0;
		while( iNode != INDEX_NONE )
		{
			const FBspNode& Node = Nodes(iNode);
			IsFront = Node.Plane.PlaneDot(Location) >= 0.0;
			Outside = Node.ChildOutside(IsFront,Outside);
			iParent = iNode;
#ifdef PLATFORM_DREAMCAST
			iNode   = (INT)Node.iChild[IsFront];
#else
			iNode   = Node.iChild[IsFront];
#endif
		}
#ifdef PLATFORM_DREAMCAST
		Result.iLeaf      = (INT)Nodes(iParent).iLeaf[IsFront];
#else
		Result.iLeaf      = Nodes(iParent).iLeaf[IsFront];
#endif
		Result.ZoneNumber = NumZones ? Nodes(iParent).iZone[IsFront] : 0;
		Result.Zone       = Zones[Result.ZoneNumber].ZoneActor ? Zones[Result.ZoneNumber].ZoneActor : Zone;
	}
	return Result;
	unguard;
}

/*---------------------------------------------------------------------------------------
   Point searching.
---------------------------------------------------------------------------------------*/

//
// Find closest vertex to a point at or below a node in the Bsp.  If no vertices
// are closer than MinRadius, returns -1.
//
static FLOAT FindNearestVertex
(
	const UModel	&Model, 
	const FVector	&SourcePoint,
	FVector			&DestPoint, 
	FLOAT			MinRadius, 
	INT				iNode, 
	INT				&pVertex
)
{
	FLOAT ResultRadius = -1.0;
	while( iNode != INDEX_NONE )
	{
		const FBspNode	*Node	= &Model.Nodes(iNode);
#ifdef PLATFORM_DREAMCAST
		INT			    iBack   = (INT)Node->iBack;
		FLOAT PlaneDist = Node->Plane.PlaneDot( SourcePoint );
		if( PlaneDist>=-MinRadius && (INT)Node->iFront!=INDEX_NONE )
		{
			// Check front.
			FLOAT TempRadius = FindNearestVertex (Model,SourcePoint,DestPoint,MinRadius,(INT)Node->iFront,pVertex);
			if (TempRadius >= 0.0) {ResultRadius = TempRadius; MinRadius = TempRadius;};
		}
		if( PlaneDist>-MinRadius && PlaneDist<=MinRadius )
		{
			// Check this node's poly's vertices.
			while( iNode != INDEX_NONE )
			{
				// Loop through all coplanars.
				Node                    = &Model.Nodes(iNode);
#ifdef PLATFORM_DREAMCAST
				const FBspSurf* Surf    = &Model.Surfs((INT)Node->iSurf);
#else
				const FBspSurf* Surf    = &Model.Surfs((INT)Node->iSurf);
#endif
				const FVector *Base	    = &Model.Points(Surf->pBase);
				FLOAT TempRadiusSquared	= FDistSquared( SourcePoint, *Base );

				if( TempRadiusSquared < Square(MinRadius) )
				{
					pVertex = Surf->pBase;
					ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
					DestPoint = *Base;
				}

				const FVert *VertPool = &Model.Verts(Node->iVertPool);
				for (BYTE B=0; B<Node->NumVertices; B++)
				{
#ifdef PLATFORM_DREAMCAST
					const FVector *Vertex   = &Model.Points((INT)VertPool->pVertex);
					FLOAT TempRadiusSquared = FDistSquared( SourcePoint, *Vertex );
					if( TempRadiusSquared < Square(MinRadius) )
					{
						pVertex      = (INT)VertPool->pVertex;
#else
					const FVector *Vertex   = &Model.Points(VertPool->pVertex);
					FLOAT TempRadiusSquared = FDistSquared( SourcePoint, *Vertex );
					if( TempRadiusSquared < Square(MinRadius) )
					{
						pVertex      = VertPool->pVertex;
#endif
						ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
						DestPoint    = *Vertex;
					}
					VertPool++;
				}
				iNode = (INT)Node->iPlane;
			}
		}
		if( PlaneDist > MinRadius )
			break;
		iNode = iBack;
#else
		INT			    iBack   = Node->iBack;
		FLOAT PlaneDist = Node->Plane.PlaneDot( SourcePoint );
		if( PlaneDist>=-MinRadius && Node->iFront!=INDEX_NONE )
		{
			// Check front.
			FLOAT TempRadius = FindNearestVertex (Model,SourcePoint,DestPoint,MinRadius,Node->iFront,pVertex);
			if (TempRadius >= 0.0) {ResultRadius = TempRadius; MinRadius = TempRadius;};
		}
		if( PlaneDist>-MinRadius && PlaneDist<=MinRadius )
		{
			// Check this node's poly's vertices.
			while( iNode != INDEX_NONE )
			{
				// Loop through all coplanars.
				Node                    = &Model.Nodes	(iNode);
				const FBspSurf* Surf    = &Model.Surfs	(Node->iSurf);
				const FVector *Base	    = &Model.Points	(Surf->pBase);
				FLOAT TempRadiusSquared	= FDistSquared( SourcePoint, *Base );

				if( TempRadiusSquared < Square(MinRadius) )
				{
					pVertex = Surf->pBase;
					ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
					DestPoint = *Base;
				}

				const FVert* VertPool = &Model.Verts(Node->iVertPool);
				for (BYTE B=0; B<Node->NumVertices; B++)
				{
					const FVector *Vertex   = &Model.Points(VertPool->pVertex);
					FLOAT TempRadiusSquared = FDistSquared( SourcePoint, *Vertex );
					if( TempRadiusSquared < Square(MinRadius) )
					{
						pVertex      = VertPool->pVertex;
						ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
						DestPoint    = *Vertex;
					}
					VertPool++;
				}
				iNode = Node->iPlane;
			}
		}
		if( PlaneDist > MinRadius )
			break;
		iNode = iBack;
#endif
	}
	return ResultRadius;
}

//
// Find Bsp node vertex nearest to a point (within a certain radius) and
// set the location.  Returns distance, or -1.0 if no point was found.
//
FLOAT UModel::FindNearestVertex
(
	const FVector	&SourcePoint,
	FVector			&DestPoint,
	FLOAT			MinRadius, 
	INT				&pVertex
) const
{
	guard(UModel::FindNearestVertex);
	return Nodes.Num() ? ::FindNearestVertex( *this,SourcePoint,DestPoint,MinRadius,0,pVertex ) : -1.0;
	unguard;
}

/*---------------------------------------------------------------------------------------
   Bound filter precompute.
---------------------------------------------------------------------------------------*/

//
// Recursive worker function for UModel::PrecomputeSphereFilter.
//
void PrecomputeSphereFilter( UModel& Model, INT iNode, const FPlane& Sphere )
{
	do
	{
		FBspNode* Node   = &Model.Nodes( iNode );
		Node->NodeFlags &= ~(NF_IsFront | NF_IsBack);
		FLOAT Dist       = Node->Plane.PlaneDot( Sphere );
		if( Dist < -Sphere.W )
		{
			Node->NodeFlags |= NF_IsBack;
#ifdef PLATFORM_DREAMCAST
			iNode            = (INT)Node->iBack;
#else
			iNode            = Node->iBack;
#endif
		}
		else
		{	
			if( Dist > Sphere.W )
				Node->NodeFlags |= NF_IsFront;
			else if( Node->iBack != INDEX_NONE )
				PrecomputeSphereFilter( Model, Node->iBack, Sphere );
#ifdef PLATFORM_DREAMCAST
			iNode            = (INT)Node->iFront;
#else
			iNode            = Node->iFront;
#endif
		}
	}
	while( iNode != INDEX_NONE );
}

//
// Precompute the front/back test for a bounding sphere.  Tags all nodes that
// the sphere falls into with a NF_IsBack tag (if the sphere is entirely in back
// of the node), a NF_IsFront tag (if the sphere is entirely in front of the node),
// or neither (if the sphere is split by the node).  This only affects nodes
// that the sphere falls in.  Thus, it is not necessary to perform any cleanup
// after precomputing the filter as long as you're sure the sphere completely
// encloses the object whose filter you're precomputing.
//
void UModel::PrecomputeSphereFilter( const FPlane& Sphere )
{
	guard(UModel::PrecomputeSphereFilter);

	if( Nodes.Num() )
		::PrecomputeSphereFilter( *this, 0, Sphere );

	unguard;
}

/*---------------------------------------------------------------------------------------
   The End.
---------------------------------------------------------------------------------------*/
