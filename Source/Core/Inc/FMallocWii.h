#ifndef _INC_FMALLOCWII
#define _INC_FMALLOCWII

#include "Core.h"
#include "FWiiHeap.h"

static constexpr size_t WII_MEM1_LIBC_RESERVE = 4u * 1024u * 1024u;
static constexpr size_t WII_MEM2_LIBC_RESERVE = 3u * 1024u * 1024u;
static constexpr size_t WII_TEXTURE_CACHE_BYTES = 16u * 1024u * 1024u;
static constexpr size_t WII_GCACHE_BYTES = 4u * 1024u * 1024u;
static constexpr size_t WII_MEM1_HOT_RESERVE = 2u * 1024u * 1024u;
static constexpr size_t WII_LARGE_ALLOC = 32u * 1024u;
static constexpr size_t WII_MAIN_STACK_BYTES = 1u * 1024u * 1024u;
#ifdef PLATFORM_WII
// More bots run out of memory; tested with 8.
static constexpr INT WII_MAX_BOTS = 8;
#endif

class CORE_API FMallocWii : public FMalloc
{
private:
	FWiiHeap Mem1;
	FWiiHeap Mem2;
	size_t PeakCombinedUsed;
	size_t MinCombinedFree;
	UBOOL bInitialized;

	void UpdateCombinedStats();
	void ReportOutOfMemory( DWORD Size, const TCHAR* Tag );

public:
	FMallocWii();

	void* Malloc( DWORD Size, const TCHAR* Tag );
	void* Realloc( void* Original, DWORD NewSize, const TCHAR* Tag );
	void Free( void* Original );
	void DumpAllocs();
	void HeapCheck();
	void Init();
	void Exit();

	UBOOL InitializeHeaps( void* Mem1Base, size_t Mem1Size, void* Mem2Base, size_t Mem2Size );
	size_t Mem1Free() const { return Mem1.FreeBytes(); }
	size_t Mem1PeakUsed() const { return Mem1.PeakUsed(); }
	size_t Mem1LargestFree() const { return Mem1.LargestFree(); }
	size_t Mem2Free() const { return Mem2.FreeBytes(); }
	size_t Mem2PeakUsed() const { return Mem2.PeakUsed(); }
	size_t Mem2LargestFree() const { return Mem2.LargestFree(); }
	size_t CombinedPeakUsed() const { return PeakCombinedUsed; }
	size_t MinCombinedFreeBytes() const { return MinCombinedFree; }
};

CORE_API FMallocWii& appWiiMalloc();
CORE_API UBOOL appWiiMemInit();
CORE_API void* appWiiTextureCache( size_t Size );
CORE_API void appWiiMemLog( FOutputDevice& Out, const TCHAR* Label );
CORE_API void appWiiStackPaint();
CORE_API size_t appWiiStackUsed();

#endif
