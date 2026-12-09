#include "GXTextureCache.h"
#include "FWiiProfile.h"

#include "FMallocWii.h"
#include <gccore.h>
#include <string.h>

namespace
{
	enum
	{
		GXENTRY_Texture = 1,
		GXENTRY_TLUTOpaque = 2,
		GXENTRY_TLUTMasked = 3,
		GXENTRY_CI8 = 1,
		GXENTRY_RGBA8 = 2
	};

	static DWORD GXTextureHash( QWORD Key, BYTE Kind )
	{
		QWORD Value = Key ^ (Key >> 29) ^ ((QWORD)Kind << 57);
		Value ^= Value >> 33;
		Value *= 0xff51afd7ed558ccdULL;
		Value ^= Value >> 33;
		return (DWORD)Value;
	}

	static DWORD GXTexturePaletteHash( const BYTE* Data, INT Count )
	{
		DWORD Hash = 2166136261u;
		for( INT i=0; i<Count*4; ++i )
			Hash = (Hash ^ Data[i]) * 16777619u;
		Hash ^= (DWORD)Count;
		return Hash;
	}

	// Light maps of dynamic lights and fire textures are marked changed every frame, also when the texels are the same.
	static UBOOL GXTextureContentHash( const FTextureInfo& Info, DWORD& Hash )
	{
		if( Info.NumMips!=1 || !Info.Mips[0] || !Info.Mips[0]->DataPtr || !(Info.Format==TEXF_RGBA7 || (Info.bParametric && Info.Format==TEXF_P8)) )
			return 0;
		const BYTE* Data = Info.Mips[0]->DataPtr;
		if( (uintptr_t)Data & 3 )
			return 0;
		DWORD H = 2166136261u;
		if( Info.Format==TEXF_RGBA7 )
		{
			// Only the texels inside the clamp are converted, the rest of each row is undefined.
			INT UClamp = Clamp<INT>( Info.UClamp>0 ? Info.UClamp : Info.USize, 1, Info.USize );
			INT VClamp = Clamp<INT>( Info.VClamp>0 ? Info.VClamp : Info.VSize, 1, Info.VSize );
			for( INT Y=0; Y<VClamp; ++Y )
			{
				const DWORD* Row = (const DWORD*)Data + Y*Info.USize;
				for( INT X=0; X<UClamp; ++X )
					H = (H ^ Row[X]) * 16777619u;
			}
			H ^= (DWORD)(UClamp<<16 | VClamp);
		}
		else
		{
			const DWORD* Words = (const DWORD*)Data;
			INT Count = Info.USize*Info.VSize/4;
			for( INT i=0; i<Count; ++i )
				H = (H ^ Words[i]) * 16777619u;
		}
		Hash = H;
		return 1;
	}

	static INT GXTextureMipDimension( INT Value, INT Level )
	{
		if( Level >= 31 )
			return 1;
		Value >>= Level;
		return Value > 0 ? Value : 1;
	}

	static INT GXTextureMipClamp( INT Value, INT Level, INT Limit )
	{
		INT Result = Value > 0 ? GXTextureMipDimension(Value,Level) : Limit;
		return Clamp<INT>( Result, 1, Limit );
	}

	static DWORD GXTextureGeneration( DWORD& Next )
	{
		++Next;
		if( !Next )
			++Next;
		return Next;
	}

	static BYTE GXDefaultTexture[64] ATTRIBUTE_ALIGN(32);
	static UBOOL GXDefaultTextureReady = 0;

	static void GXInitializeDefaultTexture()
	{
		if( GXDefaultTextureReady )
			return;
		appMemzero( GXDefaultTexture, sizeof(GXDefaultTexture) );
		for( INT i=0; i<16; ++i )
			GXDefaultTexture[i*2] = 255;
		DCFlushRange( GXDefaultTexture, sizeof(GXDefaultTexture) );
		GX_InvalidateTexAll();
		GXDefaultTextureReady = 1;
	}
}

struct FGXTextureCache::FEntry
{
	QWORD Key;
	QWORD LastUseSerial;
	FEntry* HashNext;
	FEntry* LruPrev;
	FEntry* LruNext;
	void* RawData;
	BYTE* Data;
	size_t DataBytes;
	INT Width;
	INT Height;
	INT SourceMips;
	INT MipCount;
	BYTE Kind;
	BYTE Format;
	BYTE SourceFormat;
	BYTE TlutFormat;
	DWORD Generation;
	DWORD PaletteHash;
	QWORD LastFrameTouched;
	DWORD ContentHash;
	UBOOL HasContentHash;
	UBOOL FogClear;
	UBOOL InUse;
	UBOOL Cheap;
};

FGXTextureCache::FGXTextureCache()
: Region(NULL)
, RegionSize(0)
, Entries(NULL)
, FreeList(NULL)
, Buckets(NULL)
, ArenaStart(NULL)
, LruHead(NULL)
, LruTail(NULL)
, CurrentSerial(1)
, CompletedSerial(0)
, CurrentFrameSerial(1)
, NextGeneration(0)
, TlutClock(0)
, MetaBytes(0)
, FrameBytesTouched(0)
, Initialized(0)
, WarnedDefault(0)
, FlushCallback(NULL)
, FlushContext(NULL)
, KeepSourceCallback(NULL)
, KeepSourceContext(NULL)
{
	appMemzero( &Stats, sizeof(Stats) );
	for( INT i=0; i<TexMapCount; ++i )
	{
		DrawTextures[i] = NULL;
		DrawTLUTs[i] = NULL;
		BatchTextures[i] = NULL;
		BatchTLUTs[i] = NULL;
		MapTextures[i] = NULL;
		MapTextureGenerations[i] = 0;
		MapTLUTSlots[i] = -1;
		MapTLUTGenerations[i] = 0;
		MapFilterFlags[i] = 0;
	}
	for( INT i=0; i<TlutSlotCount; ++i )
	{
		TLUTSlots[i].Entry = NULL;
		TLUTSlots[i].Key = 0;
		TLUTSlots[i].Generation = 0;
		TLUTSlots[i].LastUse = 0;
	}
}

UBOOL FGXTextureCache::Init()
{
	guard(FGXTextureCache::Init);
	if( Initialized )
		Flush();
	Entries = NULL;
	Buckets = NULL;
	ArenaStart = NULL;
	Region = NULL;
	RegionSize = 0;
	MetaBytes = 0;
	RegionSize = WII_TEXTURE_CACHE_BYTES;
	Region = appWiiTextureCache( RegionSize );
	if( !Region )
		return 0;
	uintptr_t Base = ((uintptr_t)Region + 7u) & ~(uintptr_t)7u;
	Entries = (FEntry*)Base;
	uintptr_t BucketAddress = (Base + sizeof(FEntry)*EntryCount + 7u) & ~(uintptr_t)7u;
	Buckets = (FEntry**)BucketAddress;
	uintptr_t ArenaAddress = (BucketAddress + sizeof(FEntry*)*BucketCount + 31u) & ~(uintptr_t)31u;
	uintptr_t RegionEnd = (uintptr_t)Region + RegionSize;
	if( ArenaAddress >= RegionEnd || ArenaAddress - (uintptr_t)Region >= RegionSize )
	{
		Entries = NULL;
		Buckets = NULL;
		Region = NULL;
		RegionSize = 0;
		return 0;
	}
	ArenaStart = (BYTE*)ArenaAddress;
	MetaBytes = (size_t)(ArenaStart - (BYTE*)Region);
	if( !Heap.Init(ArenaStart, RegionEnd-ArenaAddress) )
	{
		Entries = NULL;
		Buckets = NULL;
		ArenaStart = NULL;
		Region = NULL;
		RegionSize = 0;
		return 0;
	}
	ResetEntries();
	appMemzero( Buckets, sizeof(FEntry*)*BucketCount );
	LruHead = LruTail = NULL;
	appMemzero( &Stats, sizeof(Stats) );
	FrameBytesTouched = 0;
	CurrentSerial = 1;
	CompletedSerial = 0;
	CurrentFrameSerial = 1;
	NextGeneration = 0;
	TlutClock = 0;
	WarnedDefault = 0;
	for( INT i=0; i<TexMapCount; ++i )
	{
		DrawTextures[i] = DrawTLUTs[i] = MapTextures[i] = NULL;
		BatchTextures[i] = BatchTLUTs[i] = NULL;
		MapTextureGenerations[i] = 0;
		MapTLUTSlots[i] = -1;
		MapTLUTGenerations[i] = 0;
		MapFilterFlags[i] = 0;
	}
	for( INT i=0; i<TlutSlotCount; ++i )
	{
		TLUTSlots[i].Entry = NULL;
		TLUTSlots[i].Key = 0;
		TLUTSlots[i].Generation = 0;
		TLUTSlots[i].LastUse = 0;
	}
	Initialized = 1;
	GXInitializeDefaultTexture();
	return 1;
	unguard;
}

void FGXTextureCache::SetFlushCallback( FGXTextureCacheFlushCallback Callback, void* Context )
{
	FlushCallback = Callback;
	FlushContext = Context;
}

void FGXTextureCache::SetKeepSourceCallback( FGXTextureCacheKeepSourceCallback Callback, void* Context )
{
	KeepSourceCallback = Callback;
	KeepSourceContext = Context;
}

void FGXTextureCache::FlushPending()
{
	if( FlushCallback )
		FlushCallback( FlushContext );
}

void FGXTextureCache::ResetEntries()
{
	appMemzero( Entries, sizeof(FEntry)*EntryCount );
	for( INT i=0; i<EntryCount-1; ++i )
		Entries[i].HashNext = &Entries[i+1];
	FreeList = Entries;
}

FGXTextureCache::FEntry* FGXTextureCache::Find( QWORD Key, BYTE Kind ) const
{
	if( !Buckets )
		return NULL;
	DWORD Bucket = GXTextureHash(Key,Kind) & (BucketCount-1);
	for( FEntry* Entry=Buckets[Bucket]; Entry; Entry=Entry->HashNext )
		if( Entry->InUse && Entry->Key==Key && Entry->Kind==Kind )
			return Entry;
	return NULL;
}

void FGXTextureCache::Touch( FEntry* Entry )
{
	if( !Entry || Entry==LruHead )
		return;
	if( Entry->LruPrev )
		Entry->LruPrev->LruNext = Entry->LruNext;
	if( Entry->LruNext )
		Entry->LruNext->LruPrev = Entry->LruPrev;
	if( LruTail==Entry )
		LruTail = Entry->LruPrev;
	Entry->LruPrev = NULL;
	Entry->LruNext = LruHead;
	if( LruHead )
		LruHead->LruPrev = Entry;
	else
		LruTail = Entry;
	LruHead = Entry;
}

FGXTextureCache::FEntry* FGXTextureCache::NewEntry( QWORD Key, BYTE Kind )
{
	if( !FreeList && !EvictOne(NULL) )
		return NULL;
	FEntry* Entry = FreeList;
	FreeList = Entry->HashNext;
	appMemzero( Entry, sizeof(*Entry) );
	Entry->Key = Key;
	Entry->Kind = Kind;
	Entry->InUse = 1;
	DWORD Bucket = GXTextureHash(Key,Kind) & (BucketCount-1);
	Entry->HashNext = Buckets[Bucket];
	Buckets[Bucket] = Entry;
	Entry->LruNext = LruHead;
	if( LruHead )
		LruHead->LruPrev = Entry;
	else
		LruTail = Entry;
	LruHead = Entry;
	++Stats.Entries;
	UpdateByteStats();
	return Entry;
}

UBOOL FGXTextureCache::IsDrawBound( FEntry* Entry ) const
{
	for( INT i=0; i<TexMapCount; ++i )
		if( DrawTextures[i]==Entry || DrawTLUTs[i]==Entry || BatchTextures[i]==Entry || BatchTLUTs[i]==Entry )
			return 1;
	return 0;
}

void FGXTextureCache::SyncForWrite( FEntry* Entry )
{
	if( Entry && Entry->LastUseSerial>CompletedSerial )
	{
		FlushPending();
#ifdef WII_PROFILE
		WII_PROFILE_TIMER_START(ProfileGPUWaitStart);
#endif
		GX_DrawDone();
#ifdef WII_PROFILE
		WII_PROFILE_GPU_WAIT_END(ProfileGPUWaitStart);
#endif
		++Stats.GPUSyncs;
		CompletedSerial = CurrentSerial;
		++CurrentSerial;
	}
}

void FGXTextureCache::FreeData( FEntry* Entry )
{
	if( Entry && Entry->RawData )
	{
		FlushPending();
		SyncForWrite( Entry );
		Heap.Free( Entry->RawData );
		Entry->RawData = NULL;
		Entry->Data = NULL;
		Entry->DataBytes = 0;
		UpdateByteStats();
	}
}

void FGXTextureCache::Remove( FEntry* Entry )
{
	if( !Entry || !Entry->InUse )
		return;
	FreeData( Entry );
	DWORD Bucket = GXTextureHash(Entry->Key,Entry->Kind) & (BucketCount-1);
	FEntry** Link = &Buckets[Bucket];
	while( *Link && *Link!=Entry )
		Link = &(*Link)->HashNext;
	if( *Link==Entry )
		*Link = Entry->HashNext;
	if( Entry->LruPrev )
		Entry->LruPrev->LruNext = Entry->LruNext;
	else
		LruHead = Entry->LruNext;
	if( Entry->LruNext )
		Entry->LruNext->LruPrev = Entry->LruPrev;
	else
		LruTail = Entry->LruPrev;
	for( INT i=0; i<TlutSlotCount; ++i )
		if( TLUTSlots[i].Entry==Entry )
			TLUTSlots[i].Entry = NULL;
	for( INT i=0; i<TexMapCount; ++i )
	{
		if( MapTextures[i]==Entry )
		{
			MapTextures[i] = NULL;
			MapTextureGenerations[i] = 0;
			MapTLUTSlots[i] = -1;
			MapTLUTGenerations[i] = 0;
		}
		if( DrawTextures[i]==Entry )
			DrawTextures[i] = NULL;
		if( DrawTLUTs[i]==Entry )
			DrawTLUTs[i] = NULL;
	}
	Entry->InUse = 0;
	Entry->LruPrev = Entry->LruNext = NULL;
	Entry->HashNext = FreeList;
	FreeList = Entry;
	if( Stats.Entries )
		--Stats.Entries;
	UpdateByteStats();
}

UBOOL FGXTextureCache::EvictOne( FEntry* Except )
{
	// Evict entries rebuilt from RAM first: plain LRU evicted world textures that then stalled on SD reads.
	INT Scanned = 0;
	for( FEntry* Entry=LruTail; Entry && Scanned<512; Entry=Entry->LruPrev, ++Scanned )
		if( Entry->Cheap && Entry!=Except && Entry->LastFrameTouched && Entry->LastFrameTouched+30<CurrentFrameSerial && !IsDrawBound(Entry) )
		{
			FlushPending();
			Remove( Entry );
			++Stats.Evictions;
			WII_PROFILE_GX_EVICTION();
			return 1;
		}
	for( FEntry* Entry=LruTail; Entry; Entry=Entry->LruPrev )
		if( Entry!=Except && !IsDrawBound(Entry) )
		{
			FlushPending();
			Remove( Entry );
			++Stats.Evictions;
			WII_PROFILE_GX_EVICTION();
			return 1;
		}
	return 0;
}

void* FGXTextureCache::AllocateAligned( size_t Size, void*& Raw )
{
	Raw = NULL;
	if( !Size || Size > (size_t)-1 - 31u - sizeof(void*) )
		return NULL;
	Raw = Heap.Malloc( Size + 31u + sizeof(void*) );
	if( !Raw )
		return NULL;
	uintptr_t Aligned = ((uintptr_t)Raw + sizeof(void*) + 31u) & ~(uintptr_t)31u;
	((void**)Aligned)[-1] = Raw;
	return (void*)Aligned;
}

void FGXTextureCache::UpdateByteStats()
{
	Stats.BytesUsed = MetaBytes + Heap.Used();
	size_t Peak = MetaBytes + Heap.PeakUsed();
	if( Peak > Stats.PeakBytes )
		Stats.PeakBytes = Peak;
}

void FGXTextureCache::TouchFrame( FEntry* Entry )
{
	if( Entry && Entry->LastFrameTouched!=CurrentFrameSerial )
	{
		Entry->LastFrameTouched = CurrentFrameSerial;
		FrameBytesTouched += Entry->DataBytes;
	}
}

void FGXTextureCache::WarnDefault( const TCHAR* Reason )
{
	if( !WarnedDefault )
	{
		debugf( NAME_Warning, TEXT("GXDrv: using default texture: %s"), Reason );
		WarnedDefault = 1;
	}
}

void FGXTextureCache::BindDefault( INT TexMap )
{
	FlushPending();
	GXInitializeDefaultTexture();
	GXTexObj Object;
	GX_InitTexObj( &Object, GXDefaultTexture, 1, 1, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE );
	GX_InitTexObjLOD( &Object, GX_NEAR, GX_NEAR, 0.f, 0.f, 0.f, GX_FALSE, GX_FALSE, GX_ANISO_1 );
	GX_LoadTexObj( &Object, GX_TEXMAP0+TexMap );
	WII_PROFILE_GX_TEXOBJ();
	MapTextures[TexMap] = NULL;
	MapTextureGenerations[TexMap] = 0;
	MapTLUTSlots[TexMap] = -1;
	MapTLUTGenerations[TexMap] = 0;
	DrawTextures[TexMap] = NULL;
	DrawTLUTs[TexMap] = NULL;
}

void FGXTextureCache::Flush()
{
	guard(FGXTextureCache::Flush);
	FlushPending();
	if( Initialized )
	{
#ifdef WII_PROFILE
		WII_PROFILE_TIMER_START(ProfileGPUWaitStart);
#endif
		GX_DrawDone();
#ifdef WII_PROFILE
		WII_PROFILE_GPU_WAIT_END(ProfileGPUWaitStart);
#endif
		++Stats.GPUSyncs;
		CompletedSerial = CurrentSerial;
		++CurrentSerial;
		ResetEntries();
	}
	if( Buckets )
		appMemzero( Buckets, sizeof(FEntry*)*BucketCount );
	if( ArenaStart && RegionSize )
		Heap.Init( ArenaStart, (uintptr_t)Region + RegionSize - (uintptr_t)ArenaStart );
	LruHead = LruTail = NULL;
	for( INT i=0; i<TlutSlotCount; ++i )
	{
		TLUTSlots[i].Entry = NULL;
		TLUTSlots[i].Key = 0;
		TLUTSlots[i].Generation = 0;
		TLUTSlots[i].LastUse = 0;
	}
	for( INT i=0; i<TexMapCount; ++i )
	{
		MapTextures[i] = DrawTextures[i] = DrawTLUTs[i] = NULL;
		BatchTextures[i] = BatchTLUTs[i] = NULL;
		MapTextureGenerations[i] = MapTLUTGenerations[i] = MapFilterFlags[i] = 0;
		MapTLUTSlots[i] = -1;
	}
	Stats.Entries = 0;
	Stats.BytesUsed = MetaBytes;
	FrameBytesTouched = 0;
	CurrentFrameSerial = 1;
	unguard;
}

void FGXTextureCache::EndFrame()
{
	CompletedSerial = CurrentSerial;
	++CurrentSerial;
	if( FrameBytesTouched > Stats.FrameBytesTouchedPeak )
		Stats.FrameBytesTouchedPeak = FrameBytesTouched;
	FrameBytesTouched = 0;
	++CurrentFrameSerial;
	if( !CurrentFrameSerial )
		++CurrentFrameSerial;
}

UBOOL FGXTextureCache::UploadTexture( FEntry* Entry, FTextureInfo& Info, EGXTextureFormat Format, UBOOL FogMap )
{
	FlushPending();
#ifdef WII_PROFILE
	WII_PROFILE_TEX_UPLOAD_SCOPE;
#endif
	BYTE* Sources[MAX_MIPS];
	UBOOL LoadedHere[MAX_MIPS];
	appMemzero( Sources, sizeof(Sources) );
	appMemzero( LoadedHere, sizeof(LoadedHere) );
	INT SourceMips = Min<INT>( Info.NumMips, MAX_MIPS );
	INT MipCount = 0;
	size_t TotalBytes = 0;
	INT Width = Info.USize;
	INT Height = Info.VSize;
	for( INT i=0; i<SourceMips; ++i )
	{
		FMipmapBase* BaseMip = Info.Mips[i];
		INT MipWidth = GXTextureMipDimension(Width,i);
		INT MipHeight = GXTextureMipDimension(Height,i);
		if( !BaseMip || BaseMip->USize!=MipWidth || BaseMip->VSize!=MipHeight )
			break;
		BYTE* Data = BaseMip->DataPtr;
		if( Info.Texture && !Info.bParametric )
		{
			FMipmap* Mip = (FMipmap*)BaseMip;
			INT WasLoaded = Mip->DataArray.Num()>0;
			Mip->DataArray.Load();
			if( Mip->DataArray.Num()>0 )
			{
				Data = &Mip->DataArray(0);
				BaseMip->DataPtr = Data;
				LoadedHere[i] = !WasLoaded;
			}
			else
				Data = NULL;
		}
		if( !Data )
			break;
		size_t LevelBytes = GXTextureMipLevelSize( Width, Height, i, Format );
		if( !LevelBytes || TotalBytes > (size_t)-1 - LevelBytes )
			break;
		Sources[i] = Data;
		TotalBytes += LevelBytes;
		++MipCount;
	}
	if( !MipCount )
	{
		for( INT i=0; i<SourceMips; ++i )
			if( LoadedHere[i] && !Info.bRealtime )
			{
				((FMipmap*)Info.Mips[i])->DataArray.Unload();
				Info.Mips[i]->DataPtr = NULL;
			}
		WarnDefault( TEXT("mip 0 has no data") );
		return 0;
	}
	UBOOL FogClear = FogMap;
	if( FogClear )
		for( INT i=0; i<MipCount && FogClear; ++i )
		{
			INT MipWidth = GXTextureMipDimension(Width,i);
			INT MipHeight = GXTextureMipDimension(Height,i);
			INT UClamp = GXTextureMipClamp( Info.UClamp, i, MipWidth );
			INT VClamp = GXTextureMipClamp( Info.VClamp, i, MipHeight );
			for( INT Y=0; Y<VClamp && FogClear; ++Y )
				for( INT X=0; X<UClamp; ++X )
					// The fog stage adds the fog colour also where the alpha is 0, so all bytes must be 0.
					if( ((const DWORD*)Sources[i])[(size_t)Y*MipWidth+X] )
					{
						FogClear = 0;
						break;
					}
		}

	if( Entry->DataBytes!=TotalBytes || !Entry->Data )
	{
		FreeData( Entry );
		void* Raw = NULL;
		BYTE* Data = NULL;
		while( !(Data=(BYTE*)AllocateAligned(TotalBytes,Raw)) )
		{
			if( !EvictOne(Entry) )
				break;
		}
		if( !Data )
		{
			for( INT i=0; i<MipCount; ++i )
				if( LoadedHere[i] && !Info.bRealtime )
				{
					((FMipmap*)Info.Mips[i])->DataArray.Unload();
					Info.Mips[i]->DataPtr = NULL;
				}
			WarnDefault( TEXT("MEM2 cache is full") );
			return 0;
		}
		Entry->RawData = Raw;
		Entry->Data = Data;
		Entry->DataBytes = TotalBytes;
	}
	SyncForWrite( Entry );
	UBOOL ConvertedAll = 1;
	for( INT i=0; i<MipCount; ++i )
	{
		INT MipWidth = GXTextureMipDimension(Width,i);
		INT MipHeight = GXTextureMipDimension(Height,i);
		size_t Offset = GXTextureMipLevelOffset(Width,Height,i,Format);
		size_t LevelBytes = GXTextureMipLevelSize(Width,Height,i,Format);
		UBOOL Converted = 0;
		if( Info.Format==TEXF_P8 )
			Converted = GXTextureConvertCI8( Sources[i], MipWidth, MipHeight, Entry->Data+Offset, LevelBytes );
		else if( Info.Format==TEXF_RGBA7 )
		{
			INT UClamp = GXTextureMipClamp( Info.UClamp, i, MipWidth );
			INT VClamp = GXTextureMipClamp( Info.VClamp, i, MipHeight );
			Converted = GXTextureConvertBGRA7ToRGBA8( Sources[i], MipWidth, UClamp, VClamp, MipWidth, MipHeight,
				!FogMap, Entry->Data+Offset, LevelBytes );
		}
		else if( Info.Format==TEXF_RGBA8 )
			Converted = GXTextureConvertBGRA8( Sources[i], MipWidth, MipHeight, Entry->Data+Offset, LevelBytes );
		if( !Converted )
		{
			ConvertedAll = 0;
			break;
		}
	}
	// Pawn skins are evicted in play; reloading their mips from SD stalls a frame by about 50 ms per bot.
	UBOOL KeepSource = Info.Texture && Info.Texture->LODSet==LODSET_Skin && KeepSourceCallback && KeepSourceCallback( Info.Texture, KeepSourceContext );
	Entry->Cheap = 1;
	for( INT i=0; i<MipCount; ++i )
		if( LoadedHere[i] && !Info.bRealtime )
		{
			if( KeepSource )
			{
				Stats.SkinSourceBytes += ((FMipmap*)Info.Mips[i])->DataArray.Num();
				continue;
			}
			((FMipmap*)Info.Mips[i])->DataArray.Unload();
			Info.Mips[i]->DataPtr = NULL;
			Entry->Cheap = 0;
		}
	if( !ConvertedAll )
	{
		WarnDefault( TEXT("texture conversion failed") );
		return 0;
	}
	DCFlushRange( Entry->Data, Entry->DataBytes );
	GX_InvalidateTexAll();
#ifdef WII_PROFILE
	WiiProfileTexUploadScope.Commit( (uint32_t)Entry->DataBytes );
#endif
	Entry->Width = Width;
	Entry->Height = Height;
	Entry->SourceMips = Info.NumMips;
	Entry->MipCount = MipCount;
	Entry->SourceFormat = (BYTE)Info.Format;
	Entry->Format = Format==GXTF_CI8 ? GXENTRY_CI8 : GXENTRY_RGBA8;
	Entry->FogClear = FogClear;
	Entry->Generation = GXTextureGeneration( NextGeneration );
	++Stats.Uploads;
	if( Info.Format==TEXF_RGBA7 )
		++(FogMap ? Stats.FogUploads : Stats.LightUploads);
	if( Info.bRealtimeChanged )
		++Stats.RealtimeReuploads;
	Touch( Entry );
	UpdateByteStats();
	return 1;
}

FGXTextureCache::FEntry* FGXTextureCache::GetTLUT( FTextureInfo& Info, UBOOL Masked, UBOOL CheckPalette )
{
#ifdef WII_PROFILE
	WII_PROFILE_TEX_UPLOAD_SCOPE;
#endif
	if( !Info.Palette )
		return NULL;
	INT PaletteCount = 256;
	if( Info.Texture && Info.Texture->Palette )
		PaletteCount = Min<INT>( Info.Texture->Palette->Colors.Num(), 256 );
	BYTE Kind = Masked ? GXENTRY_TLUTMasked : GXENTRY_TLUTOpaque;
	FEntry* Entry = Find( Info.PaletteCacheID, Kind );
	// Hashing 1 KB on each bind costs too much, so only texture uploads check the palette.
	if( Entry && Entry->Data && !CheckPalette )
		return Entry;
	DWORD PaletteHash = GXTexturePaletteHash( (const BYTE*)Info.Palette, PaletteCount );
	UBOOL Changed = !Entry || !Entry->Data || Entry->PaletteHash!=PaletteHash;
	if( !Entry )
	{
		FlushPending();
		Entry = NewEntry( Info.PaletteCacheID, Kind );
	}
	if( !Entry )
		return NULL;
	Entry->Cheap = 1;
	if( Changed )
	{
		FlushPending();
		if( !Entry->Data )
		{
			void* Raw = NULL;
			BYTE* Data = NULL;
			while( !(Data=(BYTE*)AllocateAligned(512,Raw)) )
			{
				if( !EvictOne(Entry) )
					break;
			}
			if( !Data )
			{
				Remove( Entry );
				return NULL;
			}
			Entry->RawData = Raw;
			Entry->Data = Data;
			Entry->DataBytes = 512;
		}
		SyncForWrite( Entry );
		GXTextureConvertPaletteToTLUT( (const BYTE*)Info.Palette, PaletteCount, Masked, (uint16_t*)Entry->Data );
		DCFlushRange( Entry->Data, Entry->DataBytes );
#ifdef WII_PROFILE
		WiiProfileTexUploadScope.Commit( (uint32_t)Entry->DataBytes );
#endif
		Entry->PaletteHash = PaletteHash;
		++Stats.TLUTUploads;
		Entry->TlutFormat = Masked ? GX_TL_RGB5A3 : GX_TL_RGB565;
		Entry->Generation = GXTextureGeneration( NextGeneration );
		Entry->Width = 256;
		Entry->Height = 1;
		Touch( Entry );
		UpdateByteStats();
	}
	return Entry;
}

UBOOL FGXTextureCache::LoadTLUT( FEntry* Entry, INT TexMap, INT& Slot, DWORD& Generation )
{
	if( !Entry || !Entry->Data )
		return 0;
	for( INT i=0; i<TlutSlotCount; ++i )
		if( TLUTSlots[i].Key==Entry->Key && TLUTSlots[i].Generation==Entry->Generation )
		{
			Slot = i;
			Generation = Entry->Generation;
			TLUTSlots[i].Entry = Entry;
			TLUTSlots[i].LastUse = ++TlutClock;
			DrawTLUTs[TexMap] = Entry;
			Entry->LastUseSerial = CurrentSerial;
			TouchFrame( Entry );
			Touch( Entry );
			return 1;
		}
	INT Chosen = INDEX_NONE;
	DWORD Oldest = 0xffffffffu;
	for( INT i=0; i<TlutSlotCount; ++i )
	{
		UBOOL Bound = 0;
		for( INT j=0; j<TexMapCount; ++j )
			Bound |= DrawTLUTs[j] && TLUTSlots[i].Entry==DrawTLUTs[j];
		if( Bound )
			continue;
		if( !TLUTSlots[i].Generation )
		{
			Chosen = i;
			break;
		}
		if( TLUTSlots[i].LastUse<Oldest )
		{
			Chosen = i;
			Oldest = TLUTSlots[i].LastUse;
		}
	}
	if( Chosen==INDEX_NONE )
		return 0;
	GXTlutObj Tlut;
	GX_InitTlutObj( &Tlut, Entry->Data, Entry->TlutFormat, 256 );
	FlushPending();
	GX_LoadTlut( &Tlut, GX_TLUT0+Chosen );
	WII_PROFILE_GX_TLUT();
	++Stats.TLUTLoads;
	TLUTSlots[Chosen].Entry = Entry;
	TLUTSlots[Chosen].Key = Entry->Key;
	TLUTSlots[Chosen].Generation = Entry->Generation;
	TLUTSlots[Chosen].LastUse = ++TlutClock;
	Slot = Chosen;
	Generation = Entry->Generation;
	DrawTLUTs[TexMap] = Entry;
	Entry->LastUseSerial = CurrentSerial;
	TouchFrame( Entry );
	Touch( Entry );
	return 1;
}

UBOOL FGXTextureCache::Bind( INT TexMap, FTextureInfo& Info, DWORD PolyFlags )
{
	guard(FGXTextureCache::Bind);
	if( !Initialized || TexMap<0 || TexMap>=TexMapCount )
		return 0;
	// Same texture as the last bind of this map (a mesh or HUD run): skip the lookups.
	FEntry* Last = MapTextures[TexMap];
	if( Last && !Info.bRealtimeChanged && Last->InUse && Last->Data && Last->Kind==GXENTRY_Texture && Last->Key==Info.CacheID
	&&	MapTextureGenerations[TexMap]==Last->Generation && MapFilterFlags[TexMap]==(PolyFlags & PF_NoSmooth)
	&&	Last->Width==Info.USize && Last->Height==Info.VSize && Last->SourceMips==Info.NumMips && Last->SourceFormat==(BYTE)Info.Format )
	{
		INT Slot = MapTLUTSlots[TexMap];
		FEntry* Tlut = NULL;
		UBOOL Valid = Info.Format!=TEXF_P8 && Slot<0;
		if( Info.Format==TEXF_P8 && Info.Palette && Slot>=0 && Slot<TlutSlotCount )
		{
			Tlut = TLUTSlots[Slot].Entry;
			Valid = Tlut && Tlut->InUse && Tlut->Data && Tlut->Key==Info.PaletteCacheID
				&& Tlut->Kind==((PolyFlags & PF_Masked) ? GXENTRY_TLUTMasked : GXENTRY_TLUTOpaque)
				&& TLUTSlots[Slot].Generation==MapTLUTGenerations[TexMap] && Tlut->Generation==TLUTSlots[Slot].Generation;
		}
		if( Valid )
		{
			DrawTextures[TexMap] = Last;
			DrawTLUTs[TexMap] = Tlut;
			Last->LastUseSerial = CurrentSerial;
			if( Last->LastFrameTouched!=CurrentFrameSerial )
				TouchFrame( Last );
			if( Last!=LruHead )
				Touch( Last );
			if( Tlut )
			{
				TLUTSlots[Slot].LastUse = ++TlutClock;
				Tlut->LastUseSerial = CurrentSerial;
				if( Tlut->LastFrameTouched!=CurrentFrameSerial )
					TouchFrame( Tlut );
				if( Tlut!=LruHead )
					Touch( Tlut );
			}
			return 1;
		}
	}
	EGXTextureFormat PackedFormat;
	if( Info.Format==TEXF_P8 )
		PackedFormat = GXTF_CI8;
	else if( Info.Format==TEXF_RGBA7 || Info.Format==TEXF_RGBA8 )
		PackedFormat = GXTF_RGBA8;
	else
	{
		WarnDefault( TEXT("unsupported texture format") );
		BindDefault( TexMap );
		return 0;
	}
	INT Width = Info.USize;
	INT Height = Info.VSize;
	if( Width<=0 || Height<=0 || Width>1024 || Height>1024 || Info.NumMips<=0 )
	{
		WarnDefault( TEXT("invalid texture dimensions") );
		BindDefault( TexMap );
		return 0;
	}
	FEntry* Entry = Find( Info.CacheID, GXENTRY_Texture );
	UBOOL RealtimeChanged = Info.bRealtimeChanged;
	UBOOL Changed = !Entry || !Entry->Data || Entry->Width!=Width || Entry->Height!=Height ||
		Entry->SourceMips!=Info.NumMips || Entry->SourceFormat!=(BYTE)Info.Format || RealtimeChanged;
	if( !Entry )
	{
		FlushPending();
		Entry = NewEntry( Info.CacheID, GXENTRY_Texture );
	}
	if( !Entry )
	{
		WarnDefault( TEXT("entry table is full") );
		BindDefault( TexMap );
		return 0;
	}
	DWORD ContentHash = 0;
	UBOOL HasContentHash = RealtimeChanged && GXTextureContentHash( Info, ContentHash );
	if( Changed && HasContentHash && Entry->HasContentHash && Entry->ContentHash==ContentHash && Entry->Data
	&&	Entry->Width==Width && Entry->Height==Height && Entry->SourceMips==Info.NumMips && Entry->SourceFormat==(BYTE)Info.Format )
	{
		Changed = 0;
		Info.bRealtimeChanged = 0;
		++Stats.RealtimeSkips;
	}
	if( Changed )
	{
		FlushPending();
		UBOOL FogMap = Info.Format==TEXF_RGBA7 && (Info.CacheID & 0xff)==CID_RenderFogMap;
#ifdef WII_PROFILE
		UBOOL WasCached = Entry->Data!=NULL;
		DWORD UploadStart = appCycles();
#endif
		UBOOL Uploaded = UploadTexture(Entry,Info,PackedFormat,FogMap);
#ifdef WII_PROFILE
		// Names the textures behind upload spikes (PROFWORST shows only the total).
		FLOAT UploadMs = (appCycles()-UploadStart)*GSecondsPerCycle*1000.f;
		if( UploadMs>=2.f )
			debugf( TEXT("PROFTEX ms=%.1f bytes=%u size=%ix%i mips=%i fmt=%i realtime=%i reload=%i evictions=%u free=%u id=%08x%08x %s"),
				UploadMs, (unsigned)Entry->DataBytes, Width, Height, Info.NumMips, (INT)Info.Format, (INT)Info.bRealtime,
				(INT)WasCached, (unsigned)Stats.Evictions, (unsigned)FreeBytes(), (DWORD)(Info.CacheID>>32), (DWORD)Info.CacheID, Info.Texture ? Info.Texture->GetPathName() : TEXT("-") );
#endif
		if( !Uploaded )
		{
			Info.bRealtimeChanged = 0;
			Remove( Entry );
			BindDefault( TexMap );
			return 0;
		}
		Info.bRealtimeChanged = 0;
		Entry->ContentHash = ContentHash;
		Entry->HasContentHash = HasContentHash;
	}
	else
	{
		Touch( Entry );
		Entry->LastUseSerial = CurrentSerial;
	}

	INT TlutSlot = -1;
	DWORD TlutGeneration = 0;
	FEntry* TlutEntry = NULL;
	if( Info.Format==TEXF_P8 )
	{
		// Keeps the texels of this map safe from evictions for its palette.
		DrawTextures[TexMap] = Entry;
		TlutEntry = GetTLUT( Info, (PolyFlags & PF_Masked)!=0, Changed || RealtimeChanged );
		if( !TlutEntry || !LoadTLUT(TlutEntry,TexMap,TlutSlot,TlutGeneration) )
		{
			WarnDefault( TEXT("palette cache is full") );
			BindDefault( TexMap );
			return 0;
		}
	}

	UBOOL SameTexture = MapTextures[TexMap]==Entry && MapTextureGenerations[TexMap]==Entry->Generation;
	UBOOL SameTLUT = TlutSlot<0 ? MapTLUTSlots[TexMap]<0 : MapTLUTSlots[TexMap]==TlutSlot && MapTLUTGenerations[TexMap]==TlutGeneration;
	DWORD FilterFlags = PolyFlags & PF_NoSmooth;
	if( !SameTexture || !SameTLUT || MapFilterFlags[TexMap]!=FilterFlags )
	{
		GXTexObj Object;
		BYTE Wrap = Info.Format==TEXF_RGBA7 ? GX_CLAMP : GX_REPEAT;
		if( Info.Format==TEXF_P8 )
			GX_InitTexObjCI( &Object, Entry->Data, Width, Height, GX_TF_CI8, Wrap, Wrap, Entry->MipCount>1, GX_TLUT0+TlutSlot );
		else
			GX_InitTexObj( &Object, Entry->Data, Width, Height, GX_TF_RGBA8, Wrap, Wrap, Entry->MipCount>1 );
		BYTE MinFilter = GX_LINEAR;
		BYTE MagFilter = GX_LINEAR;
		if( PolyFlags & PF_NoSmooth )
		{
			MinFilter = Entry->MipCount>1 ? GX_NEAR_MIP_NEAR : GX_NEAR;
			MagFilter = GX_NEAR;
		}
		else if( Info.Format==TEXF_P8 && Entry->MipCount>1 )
			MinFilter = GX_LIN_MIP_NEAR;
		else if( Entry->MipCount>1 )
			MinFilter = GX_LIN_MIP_LIN;
		GX_InitTexObjLOD( &Object, MinFilter, MagFilter, 0.f, (FLOAT)(Entry->MipCount-1), 0.f, GX_FALSE, GX_FALSE, GX_ANISO_1 );
		FlushPending();
		GX_LoadTexObj( &Object, GX_TEXMAP0+TexMap );
		WII_PROFILE_GX_TEXOBJ();
	}
	MapTextures[TexMap] = Entry;
	MapTextureGenerations[TexMap] = Entry->Generation;
	MapTLUTSlots[TexMap] = TlutSlot;
	MapTLUTGenerations[TexMap] = TlutGeneration;
	MapFilterFlags[TexMap] = FilterFlags;
	DrawTextures[TexMap] = Entry;
	DrawTLUTs[TexMap] = TlutEntry;
	Entry->LastUseSerial = CurrentSerial;
	TouchFrame( Entry );
	Touch( Entry );
	return 1;
	unguard;
}

UBOOL FGXTextureCache::IsFogMapClear( INT TexMap ) const
{
	FEntry* Entry = TexMap>=0 && TexMap<TexMapCount ? MapTextures[TexMap] : NULL;
	return Entry && Entry->InUse && Entry->FogClear;
}

void FGXTextureCache::GetStats( FGXTextureCacheStats& OutStats ) const
{
	OutStats = Stats;
}

void FGXTextureCache::GetStatsLine( TCHAR* Result ) const
{
	if( !Result )
		return;
	appSprintf( Result, TEXT("entries=%d bytes_used=%u peak_bytes=%u uploads=%u light_uploads=%u fog_uploads=%u realtime_reuploads=%u evictions=%u gpu_syncs=%u frame_bytes_touched_peak=%u tlut_loads=%u tlut_uploads=%u realtime_skips=%u skin_source_bytes=%u"),
		Stats.Entries, (unsigned)Stats.BytesUsed, (unsigned)Stats.PeakBytes, (unsigned)Stats.Uploads,
		(unsigned)Stats.LightUploads, (unsigned)Stats.FogUploads, (unsigned)Stats.RealtimeReuploads, (unsigned)Stats.Evictions,
		(unsigned)Stats.GPUSyncs, (unsigned)Stats.FrameBytesTouchedPeak, (unsigned)Stats.TLUTLoads, (unsigned)Stats.TLUTUploads, (unsigned)Stats.RealtimeSkips,
		(unsigned)Stats.SkinSourceBytes );
}
