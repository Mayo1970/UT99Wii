#ifdef PLATFORM_WII

#include "CorePrivate.h"
#include "FMallocWii.h"

#include <gccore.h>
#include <ogc/irq.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FMallocWii GMemAllocWii;
static int GMemInitState = 0;
static uint8_t* GTextureCache = NULL;
static size_t GTextureCacheSize = 0;
static UBOOL GReportingOutOfMemory = 0;
static size_t GMem1Total = 0;
static size_t GMem2Total = 0;

static uintptr_t AlignUp32( uintptr_t Value )
{
	return (Value + 31u) & ~(uintptr_t)31u;
}

static uintptr_t AlignDown32( uintptr_t Value )
{
	return Value & ~(uintptr_t)31u;
}

static UBOOL WiiTagEquals( const TCHAR* Tag, const TCHAR* Name, INT Length )
{
	return Tag && Tag[0] == Name[0] && appStrlen(Tag) == Length && appStrcmp(Tag,Name) == 0;
}

static UBOOL IsHotTag( const TCHAR* Tag )
{
	if( !Tag )
		return 0;
	switch( Tag[0] )
	{
	case TEXT('M'):
		return WiiTagEquals( Tag, TEXT("MemChunk"), 8 );
	case TEXT('H'):
		return WiiTagEquals( Tag, TEXT("HashMapHash"), 11 );
	case TEXT('F'):
		return WiiTagEquals( Tag, TEXT("FCollisionHash"), 14 )
			|| WiiTagEquals( Tag, TEXT("FCollisionLink"), 14 )
			|| WiiTagEquals( Tag, TEXT("FStampedPoint"), 13 )
			|| WiiTagEquals( Tag, TEXT("FDynamicsCache"), 14 );
	case TEXT('C'):
		return WiiTagEquals( Tag, TEXT("CacheItems"), 10 );
	case TEXT('O'):
		return WiiTagEquals( Tag, TEXT("ObjectStateFrame"), 16 );
	default:
		return 0;
	}
}

static UBOOL IsCacheMemoryTag( const TCHAR* Tag )
{
	return WiiTagEquals( Tag, TEXT("CacheMemory"), 11 );
}

FMallocWii::FMallocWii()
: PeakCombinedUsed(0), MinCombinedFree(0), bInitialized(0)
{}

void FMallocWii::UpdateCombinedStats()
{
	size_t Used = Mem1.Used() + Mem2.Used();
	size_t Free = Mem1.FreeBytes() + Mem2.FreeBytes();
	if( Used > PeakCombinedUsed )
		PeakCombinedUsed = Used;
	if( !MinCombinedFree || Free < MinCombinedFree )
		MinCombinedFree = Free;
}

UBOOL FMallocWii::InitializeHeaps( void* Mem1Base, size_t Mem1Size, void* Mem2Base, size_t Mem2Size )
{
	if( bInitialized )
		return 1;
	if( !Mem1.Init(Mem1Base,Mem1Size) || !Mem2.Init(Mem2Base,Mem2Size) )
		return 0;
	PeakCombinedUsed = 0;
	MinCombinedFree = Mem1.FreeBytes() + Mem2.FreeBytes();
	bInitialized = 1;
	return 1;
}

void FMallocWii::ReportOutOfMemory( DWORD Size, const TCHAR* Tag )
{
	if( GReportingOutOfMemory )
		return;
	size_t Mem1Free, Mem1Largest, Mem2Free, Mem2Largest;
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	Mem1Free = Mem1.FreeBytes();
	Mem1Largest = Mem1.LargestFree();
	Mem2Free = Mem2.FreeBytes();
	Mem2Largest = Mem2.LargestFree();
	IRQ_Restore( InterruptLevel );
	// Stays set: the error path allocates again and must not recurse into appErrorf.
	GReportingOutOfMemory = 1;
	appErrorf( TEXT("Wii out of memory: %u bytes, tag %s; MEM1 free/largest %u/%u, MEM2 free/largest %u/%u"),
		Size, Tag ? Tag : TEXT("NULL"), (DWORD)Mem1Free, (DWORD)Mem1Largest,
		(DWORD)Mem2Free, (DWORD)Mem2Largest );
}

void* FMallocWii::Malloc( DWORD Size, const TCHAR* Tag )
{
	if( !bInitialized )
		return NULL;
	UBOOL Hot = IsHotTag(Tag);
	UBOOL Large = Size >= WII_LARGE_ALLOC || IsCacheMemoryTag(Tag);
	void* Result = NULL;
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	if( Hot )
	{
		Result = Mem1.Malloc(Size);
		if( !Result )
			Result = Mem2.Malloc(Size);
	}
	else if( Large )
	{
		Result = Mem2.Malloc(Size);
		if( !Result )
			Result = Mem1.Malloc(Size);
	}
	else
	{
		Result = Mem1.Malloc(Size);
		if( Result && Mem1.FreeBytes() < WII_MEM1_HOT_RESERVE )
		{
			Mem1.Free(Result);
			Result = NULL;
		}
		if( !Result )
			Result = Mem2.Malloc(Size);
		if( !Result )
			Result = Mem1.Malloc(Size);
	}
	if( Result )
		UpdateCombinedStats();
	IRQ_Restore( InterruptLevel );
	if( !Result )
		ReportOutOfMemory( Size, Tag );
	return Result;
}

void* FMallocWii::Realloc( void* Original, DWORD NewSize, const TCHAR* Tag )
{
	if( !Original )
		return NewSize ? Malloc(NewSize,Tag) : NULL;
	if( !NewSize )
	{
		Free(Original);
		return NULL;
	}
	UBOOL InMem1 = Mem1.Owns(Original);
	UBOOL InMem2 = Mem2.Owns(Original);
	if( !InMem1 && !InMem2 )
		return realloc( Original, NewSize );

	FWiiHeap& Current = InMem1 ? Mem1 : Mem2;
	UBOOL Hot = IsHotTag(Tag);
	UBOOL Large = NewSize >= WII_LARGE_ALLOC || IsCacheMemoryTag(Tag);
	UBOOL PreferMem1;
	size_t OldSize;
	void* Result = NULL;
	UBOOL ResizedInPlace = 0;
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	PreferMem1 = Hot || (!Large && (InMem1 || Mem1.FreeBytes() >= WII_MEM1_HOT_RESERVE));
	FWiiHeap& Preferred = PreferMem1 ? Mem1 : Mem2;
	FWiiHeap& Other = PreferMem1 ? Mem2 : Mem1;
	OldSize = Current.UsableSize(Original);
	if( &Current == &Preferred && Current.TryResizeInPlace(Original,NewSize) )
	{
		ResizedInPlace = 1;
		if( !(&Current == &Mem1 && !Hot && Mem1.FreeBytes() < WII_MEM1_HOT_RESERVE) )
		{
			UpdateCombinedStats();
			IRQ_Restore( InterruptLevel );
			return Original;
		}
	}
	if( PreferMem1 )
	{
		Result = Mem1.Malloc(NewSize);
		if( Result && !Hot && Mem1.FreeBytes() < WII_MEM1_HOT_RESERVE )
		{
			Mem1.Free(Result);
			Result = NULL;
		}
	}
	else
		Result = Mem2.Malloc(NewSize);
	if( !Result )
		Result = Other.Malloc(NewSize);
	// A block that cannot move to its preferred arena can still shrink or grow where it is.
	if( !Result && !ResizedInPlace )
		ResizedInPlace = Current.TryResizeInPlace(Original,NewSize);
	if( !Result && ResizedInPlace )
	{
		UpdateCombinedStats();
		IRQ_Restore( InterruptLevel );
		return Original;
	}
	// As in Malloc, the MEM1 hot reserve gives way once MEM2 is full.
	if( !Result && PreferMem1 && !Hot )
		Result = Mem1.Malloc(NewSize);
	if( Result )
		UpdateCombinedStats();
	IRQ_Restore( InterruptLevel );
	if( !Result )
	{
		ReportOutOfMemory( NewSize, Tag );
		return NULL;
	}
	memcpy( Result, Original, OldSize < NewSize ? OldSize : NewSize );
	Free( Original );
	return Result;
}

void FMallocWii::Free( void* Original )
{
	if( !Original )
		return;
	FWiiHeap* Heap = Mem1.Owns(Original) ? &Mem1 : (Mem2.Owns(Original) ? &Mem2 : NULL);
	if( !Heap )
	{
		free( Original );
		return;
	}
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	Heap->Free(Original);
	UpdateCombinedStats();
	IRQ_Restore( InterruptLevel );
}

void FMallocWii::DumpAllocs()
{
	appWiiMemLog( *GLog, TEXT("DumpAllocs") );
}

void FMallocWii::HeapCheck()
{
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	UBOOL Ok = Mem1.Check() && Mem2.Check();
	IRQ_Restore( InterruptLevel );
	if( !Ok )
		appErrorf( TEXT("Wii heap check failed") );
}

void FMallocWii::Init()
{
	if( !appWiiMemInit() )
		appErrorf( TEXT("Wii memory arenas could not be initialized") );
}

void FMallocWii::Exit()
{}

FMallocWii& appWiiMalloc()
{
	return GMemAllocWii;
}

UBOOL appWiiMemInit()
{
	if( GMemInitState )
		return GMemInitState > 0;
	GMemInitState = -1;
	uintptr_t Mem1Lo = (uintptr_t)SYS_GetArena1Lo();
	uintptr_t Mem1Hi = AlignDown32( (uintptr_t)SYS_GetArena1Hi() );
	uintptr_t RawMem2Lo = (uintptr_t)SYS_GetArena2Lo();
	if( RawMem2Lo > UINTPTR_MAX - 31u )
		return 0;
	uintptr_t Mem2Lo = AlignUp32( RawMem2Lo );
	uintptr_t Mem2Hi = AlignDown32( (uintptr_t)SYS_GetArena2Hi() );
	if( Mem1Lo > UINTPTR_MAX - WII_MEM1_LIBC_RESERVE - 31u || Mem2Lo > Mem2Hi )
		return 0;
	uintptr_t Mem1Base = AlignUp32( Mem1Lo + WII_MEM1_LIBC_RESERVE );
	if( Mem1Base >= Mem1Hi )
		return 0;
	uintptr_t Mem1Size = AlignDown32( Mem1Hi - Mem1Base );
	uintptr_t Mem2Available = Mem2Hi - Mem2Lo;
	if( Mem2Available <= WII_MEM2_LIBC_RESERVE + WII_TEXTURE_CACHE_BYTES )
		return 0;
	uintptr_t Mem2EngineSize = AlignDown32( Mem2Available - WII_MEM2_LIBC_RESERVE - WII_TEXTURE_CACHE_BYTES );
	uintptr_t Mem2Base = Mem2Lo + WII_TEXTURE_CACHE_BYTES;
	uintptr_t Mem2CustomEnd = Mem2Base + Mem2EngineSize;
	if( Mem2EngineSize < 32u || Mem2CustomEnd > Mem2Hi )
		return 0;
	if( !GMemAllocWii.InitializeHeaps( (void*)Mem1Base, Mem1Size, (void*)Mem2Base, Mem2EngineSize ) )
		return 0;
	GTextureCache = (uint8_t*)Mem2Lo;
	GTextureCacheSize = WII_TEXTURE_CACHE_BYTES;
	GMem1Total = Mem1Size;
	GMem2Total = Mem2EngineSize;
	SYS_SetArena1Hi( (void*)Mem1Base );
	SYS_SetArena2Lo( (void*)Mem2CustomEnd );
	GMemInitState = 1;
	return 1;
}

void* appWiiTextureCache( size_t Size )
{
	return GMemInitState > 0 && Size <= GTextureCacheSize ? GTextureCache : NULL;
}

void appWiiMemLog( FOutputDevice& Out, const TCHAR* Label )
{
	size_t Mem1Free, Mem1Peak, Mem1Largest;
	size_t Mem2Free, Mem2Peak, Mem2Largest;
	size_t MinFree, CombinedPeak;
	u32 InterruptLevel;
	InterruptLevel = IRQ_Disable();
	Mem1Free = GMemAllocWii.Mem1Free();
	Mem1Peak = GMemAllocWii.Mem1PeakUsed();
	Mem1Largest = GMemAllocWii.Mem1LargestFree();
	Mem2Free = GMemAllocWii.Mem2Free();
	Mem2Peak = GMemAllocWii.Mem2PeakUsed();
	Mem2Largest = GMemAllocWii.Mem2LargestFree();
	MinFree = GMemAllocWii.MinCombinedFreeBytes();
	CombinedPeak = GMemAllocWii.CombinedPeakUsed();
	IRQ_Restore( InterruptLevel );
	uintptr_t Mem1Lo = (uintptr_t)SYS_GetArena1Lo();
	uintptr_t Mem1Hi = (uintptr_t)SYS_GetArena1Hi();
	uintptr_t Mem2Lo = (uintptr_t)SYS_GetArena2Lo();
	uintptr_t Mem2Hi = (uintptr_t)SYS_GetArena2Hi();
	size_t Mem1ArenaLeft = Mem1Hi > Mem1Lo ? Mem1Hi - Mem1Lo : 0;
	size_t Mem2ArenaLeft = Mem2Hi > Mem2Lo ? Mem2Hi - Mem2Lo : 0;
	Out.Logf( TEXT("Memory [%s]: MEM1 free/total/peak/largest %u/%u/%u/%u KB, MEM2 free/total/peak/largest %u/%u/%u/%u KB, combined peak-used %u KB, min free both %u KB, libc MEM1 arena left %u KB, MEM2 arena left %u KB, stack %u/%u KB"),
		Label ? Label : TEXT("?"), (DWORD)(Mem1Free/1024), (DWORD)(GMem1Total/1024),
		(DWORD)(Mem1Peak/1024), (DWORD)(Mem1Largest/1024), (DWORD)(Mem2Free/1024),
		(DWORD)(GMem2Total/1024), (DWORD)(Mem2Peak/1024), (DWORD)(Mem2Largest/1024),
		(DWORD)(CombinedPeak/1024), (DWORD)(MinFree/1024), (DWORD)(Mem1ArenaLeft/1024), (DWORD)(Mem2ArenaLeft/1024),
		(DWORD)(appWiiStackUsed()/1024), (DWORD)(WII_MAIN_STACK_BYTES/1024) );
}

void* appWiiNew( size_t Size )
{
	return appMalloc( Size ? Size : 1, TEXT("new") );
}

void appWiiDelete( void* Ptr )
{
	if( Ptr )
		appFree( Ptr );
}

static uint8_t GMainStack[WII_MAIN_STACK_BYTES] __attribute__((aligned(32)));
// crt0 reads this pointer before SYS_Init installs the Wii services.
extern "C" { void* __ppc_main_sp = GMainStack + sizeof(GMainStack); }

void appWiiStackPaint()
{
	volatile uint8_t Marker = 0;
	uintptr_t Base = (uintptr_t)GMainStack;
	uintptr_t End = Base + sizeof(GMainStack);
	uintptr_t Current = (uintptr_t)&Marker;
	const uintptr_t Margin = 256;
	if( Current <= Base + Margin )
		return;
	uintptr_t PaintEnd = Current - Margin;
	if( PaintEnd > End )
		PaintEnd = End;
	memset( GMainStack, 0xcd, PaintEnd - Base );
}

size_t appWiiStackUsed()
{
	uintptr_t Base = (uintptr_t)GMainStack;
	uintptr_t End = Base + sizeof(GMainStack);
	uintptr_t Scan = Base;
	while( Scan < End && *(const uint8_t*)Scan == 0xcd )
		++Scan;
	return End - Scan;
}

#endif
