#ifndef _INC_GXTEXTURECACHE
#define _INC_GXTEXTURECACHE

#include "Engine.h"
#include "FWiiHeap.h"
#include "GXTextureConvert.h"

struct FTextureInfo;
typedef void (*FGXTextureCacheFlushCallback)(void* Context);
typedef UBOOL (*FGXTextureCacheKeepSourceCallback)(UTexture* Texture, void* Context);

struct FGXTextureCacheStats
{
	INT Entries;
	size_t BytesUsed;
	size_t PeakBytes;
	DWORD Uploads;
	DWORD LightUploads;
	DWORD FogUploads;
	DWORD RealtimeReuploads;
	DWORD Evictions;
	DWORD GPUSyncs;
	size_t FrameBytesTouchedPeak;
	DWORD TLUTLoads;
	DWORD TLUTUploads;
	DWORD RealtimeSkips;
	size_t SkinSourceBytes;
};

class FGXTextureCache
{
public:
	FGXTextureCache();
	UBOOL Init();
	void Flush();
	void SetFlushCallback( FGXTextureCacheFlushCallback Callback, void* Context );
	void SetKeepSourceCallback( FGXTextureCacheKeepSourceCallback Callback, void* Context );
	void BeginDraw();
	void BeginBatch();
	void EndBatch();
	void EndFrame();
	UBOOL Bind( INT TexMap, FTextureInfo& Info, DWORD PolyFlags );
	UBOOL IsFogMapClear( INT TexMap ) const;
	size_t FreeBytes() const { return Initialized ? Heap.FreeBytes() : 0; }
	void GetStats( FGXTextureCacheStats& OutStats ) const;
	void GetStatsLine( TCHAR* Result ) const;

private:
	struct FEntry;
	struct FTlutSlot
	{
		FEntry* Entry;
		QWORD Key;
		DWORD Generation;
		DWORD LastUse;
	};

	static const INT EntryCount = 4096;
	static const INT BucketCount = 8192;
	static const INT TexMapCount = 8;
	static const INT TlutSlotCount = 16;

	void* Region;
	size_t RegionSize;
	FEntry* Entries;
	FEntry* FreeList;
	FEntry** Buckets;
	BYTE* ArenaStart;
	FWiiHeap Heap;
	FEntry* LruHead;
	FEntry* LruTail;
	FEntry* DrawTextures[TexMapCount];
	FEntry* DrawTLUTs[TexMapCount];
	FEntry* BatchTextures[TexMapCount];
	FEntry* BatchTLUTs[TexMapCount];
	FEntry* MapTextures[TexMapCount];
	DWORD MapTextureGenerations[TexMapCount];
	INT MapTLUTSlots[TexMapCount];
	DWORD MapTLUTGenerations[TexMapCount];
	DWORD MapFilterFlags[TexMapCount];
	FTlutSlot TLUTSlots[TlutSlotCount];
	QWORD CurrentSerial;
	QWORD CompletedSerial;
	QWORD CurrentFrameSerial;
	DWORD NextGeneration;
	DWORD TlutClock;
	size_t MetaBytes;
	size_t FrameBytesTouched;
	FGXTextureCacheStats Stats;
	UBOOL Initialized;
	UBOOL WarnedDefault;
	FGXTextureCacheFlushCallback FlushCallback;
	void* FlushContext;
	FGXTextureCacheKeepSourceCallback KeepSourceCallback;
	void* KeepSourceContext;

	FEntry* Find( QWORD Key, BYTE Kind ) const;
	FEntry* NewEntry( QWORD Key, BYTE Kind );
	void ResetEntries();
	void Touch( FEntry* Entry );
	void Remove( FEntry* Entry );
	UBOOL IsDrawBound( FEntry* Entry ) const;
	UBOOL EvictOne( FEntry* Except );
	void SyncForWrite( FEntry* Entry );
	void* AllocateAligned( size_t Size, void*& Raw );
	void FreeData( FEntry* Entry );
	UBOOL UploadTexture( FEntry* Entry, FTextureInfo& Info, EGXTextureFormat Format, UBOOL FogMap );
	FEntry* GetTLUT( FTextureInfo& Info, UBOOL Masked, UBOOL CheckPalette );
	UBOOL LoadTLUT( FEntry* Entry, INT TexMap, INT& Slot, DWORD& Generation );
	void BindDefault( INT TexMap );
	void WarnDefault( const TCHAR* Reason );
	void UpdateByteStats();
	void TouchFrame( FEntry* Entry );
	void FlushPending();
};

#endif
