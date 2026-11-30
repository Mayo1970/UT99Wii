#include "FWiiHeap.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <array>
#include <vector>

struct FEntry
{
	uint8_t* Ptr;
	size_t Size;
	uint8_t Pattern;
};

static uint32_t RandomState = 0x51a7c39du;

static uint32_t NextRandom()
{
	RandomState ^= RandomState << 13;
	RandomState ^= RandomState >> 17;
	RandomState ^= RandomState << 5;
	return RandomState;
}

static void VerifyEntry( const FEntry& Entry )
{
	for( size_t i=0; i<Entry.Size; ++i )
		assert( Entry.Ptr[i] == Entry.Pattern );
}

static void FillEntry( FEntry& Entry, size_t Start=0 )
{
	for( size_t i=Start; i<Entry.Size; ++i )
		Entry.Ptr[i] = Entry.Pattern;
}

int main()
{
	std::vector<uint8_t> Storage( 1024u * 1024u + 64u );
	FWiiHeap Heap;
	assert( !Heap.Init(NULL,Storage.size()) );
	assert( !Heap.Init(Storage.data(),8) );
	assert( Heap.Init(Storage.data()+1,Storage.size()-1) );
	assert( Heap.Check() );
	assert( !Heap.Malloc((size_t)-1) );
	assert( !Heap.Malloc((size_t)UINT32_MAX) );

	void* Zero = Heap.Malloc(0);
	void* One = Heap.Malloc(1);
	assert( Zero && One && Heap.Owns(Zero) && Heap.Owns(One) );
	assert( ((uintptr_t)Zero & 7u) == 0 && ((uintptr_t)One & 7u) == 0 );
	assert( Heap.UsableSize(Zero) >= 1 && Heap.UsableSize(One) >= 1 );
	Heap.Free(Zero);
	Heap.Free(One);
	assert( Heap.Check() );

	void* A = Heap.Malloc(64);
	void* B = Heap.Malloc(64);
	void* C = Heap.Malloc(64);
	assert( A && B && C );
	Heap.Free(A);
	Heap.Free(C);
	Heap.Free(B);
	assert( Heap.Check() );
	size_t WholeFree = Heap.FreeBytes();
	assert( Heap.LargestFree() == WholeFree );

	A = Heap.Malloc(64);
	B = Heap.Malloc(64);
	C = Heap.Malloc(64);
	assert( A && B && C );
	memset( A, 0x6d, 64 );
	Heap.Free(B);
	assert( Heap.TryResizeInPlace(A,112) );
	for( size_t i=0; i<64; ++i )
		assert( ((uint8_t*)A)[i] == 0x6d );
	assert( Heap.UsableSize(A) >= 112 );
	assert( Heap.TryResizeInPlace(A,24) );
	Heap.Free(A);
	Heap.Free(C);
	assert( Heap.Check() && Heap.FreeBytes() == WholeFree );

	std::array<FEntry,128> Entries = {};
	for( unsigned int Step=0; Step<200000; ++Step )
	{
		FEntry& Entry = Entries[NextRandom() % Entries.size()];
		if( !Entry.Ptr )
		{
			Entry.Size = NextRandom() % 8193;
			Entry.Pattern = (uint8_t)(NextRandom() | 1u);
			Entry.Ptr = (uint8_t*)Heap.Malloc(Entry.Size);
			if( Entry.Ptr )
				FillEntry(Entry);
		}
		else if( (NextRandom() & 3u) == 0 )
		{
			VerifyEntry(Entry);
			Heap.Free(Entry.Ptr);
			Entry = {};
		}
		else
		{
			VerifyEntry(Entry);
			size_t NewSize = NextRandom() % 8193;
			if( NewSize && Heap.TryResizeInPlace(Entry.Ptr,NewSize) )
			{
				size_t Kept = std::min( Entry.Size, NewSize );
				for( size_t i=0; i<Kept; ++i )
					assert( Entry.Ptr[i] == Entry.Pattern );
				Entry.Size = NewSize;
				FillEntry(Entry,Kept);
			}
		}
		assert( Heap.Check() );
	}
	for( FEntry& Entry : Entries )
	{
		if( Entry.Ptr )
		{
			VerifyEntry(Entry);
			Heap.Free(Entry.Ptr);
		}
	}
	assert( Heap.Check() && Heap.Used() == 0 && Heap.FreeBytes() == WholeFree );

	std::vector<void*> Exhausted;
	for( ;; )
	{
		void* Ptr = Heap.Malloc(1024);
		if( !Ptr )
			break;
		memset( Ptr, 0xa9, 1024 );
		Exhausted.push_back(Ptr);
	}
	assert( !Exhausted.empty() && Heap.Check() );
	for( void* Ptr : Exhausted )
		Heap.Free(Ptr);
	assert( Heap.Check() && Heap.FreeBytes() == WholeFree );
	printf( "wii heap: PASS\n" );
	return 0;
}
