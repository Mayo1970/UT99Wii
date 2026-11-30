#ifndef _INC_FWIIHEAP
#define _INC_FWIIHEAP

#include <stdint.h>
#include <stddef.h>
#include <string.h>

class FWiiHeap
{
private:
	struct FBlock
	{
		uint32_t SizeFlags;
		uint32_t PrevSize;
	};

	struct FLinks
	{
		FBlock* Prev;
		FBlock* Next;
	};

	enum
	{
		HEADER_SIZE = 8,
		FLAG_FREE = 1,
		FLAG_CHECKED = 2,
		FL_COUNT = 32,
		SL_COUNT = 16,
		SL_BITS = 4
	};

	uint8_t* mBase;
	uint32_t mSize;
	uint32_t mUsed;
	uint32_t mFree;
	uint32_t mPeak;
	uint32_t mFLBitmap;
	uint16_t mSLBitmap[FL_COUNT];
	FBlock* mBins[FL_COUNT][SL_COUNT];

	static uint32_t AlignUp8( uint32_t Value )
	{
		return (Value + 7u) & ~7u;
	}

	static uint32_t BlockSize( const FBlock* Block )
	{
		return Block->SizeFlags & ~7u;
	}

	static bool IsFreeBlock( const FBlock* Block )
	{
		return (Block->SizeFlags & FLAG_FREE) != 0;
	}

	static void SetBlock( FBlock* Block, uint32_t Size, bool IsFree )
	{
		Block->SizeFlags = Size | (IsFree ? (uint32_t)FLAG_FREE : 0u);
	}

	static uint32_t MinBlockSize()
	{
		return AlignUp8( HEADER_SIZE + (uint32_t)sizeof(FLinks) );
	}

	static FLinks* Links( FBlock* Block )
	{
		return (FLinks*)((uint8_t*)Block + HEADER_SIZE);
	}

	static uint32_t Log2( uint32_t Value )
	{
		return 31u - (uint32_t)__builtin_clz( Value );
	}

	static void MapSize( uint32_t Size, uint32_t& FL, uint32_t& SL )
	{
		FL = Log2( Size );
		uint32_t Shift = FL > SL_BITS ? FL - SL_BITS : 0;
		SL = (Size >> Shift) - SL_COUNT;
		if( SL >= SL_COUNT )
			SL = SL_COUNT - 1;
	}

	static bool MapRequest( uint32_t Size, uint32_t& FL, uint32_t& SL )
	{
		FL = Log2( Size );
		uint32_t Shift = FL > SL_BITS ? FL - SL_BITS : 0;
		uint64_t Unit = (uint64_t)1 << Shift;
		uint64_t Rounded = ((uint64_t)Size + Unit - 1) & ~(Unit - 1);
		if( Rounded > UINT32_MAX )
			return false;
		uint32_t RoundedSize = (uint32_t)Rounded;
		FL = Log2( RoundedSize );
		Shift = FL > SL_BITS ? FL - SL_BITS : 0;
		SL = (RoundedSize >> Shift) - SL_COUNT;
		if( SL >= SL_COUNT )
			SL = 0;
		return FL < FL_COUNT;
	}

	void InsertFree( FBlock* Block )
	{
		uint32_t FL, SL;
		MapSize( BlockSize(Block), FL, SL );
		FLinks* Node = Links(Block);
		Node->Prev = NULL;
		Node->Next = mBins[FL][SL];
		if( Node->Next )
			Links(Node->Next)->Prev = Block;
		mBins[FL][SL] = Block;
		mSLBitmap[FL] |= (uint16_t)(1u << SL);
		mFLBitmap |= (uint32_t)1u << FL;
	}

	void RemoveFree( FBlock* Block )
	{
		uint32_t FL, SL;
		MapSize( BlockSize(Block), FL, SL );
		FLinks* Node = Links(Block);
		if( Node->Prev )
			Links(Node->Prev)->Next = Node->Next;
		else
			mBins[FL][SL] = Node->Next;
		if( Node->Next )
			Links(Node->Next)->Prev = Node->Prev;
		if( !mBins[FL][SL] )
		{
			mSLBitmap[FL] &= (uint16_t)~(1u << SL);
			if( !mSLBitmap[FL] )
				mFLBitmap &= ~((uint32_t)1u << FL);
		}
	}

	FBlock* FindFit( uint32_t Need, uint32_t& FL, uint32_t& SL ) const
	{
		if( !MapRequest(Need, FL, SL) )
			return NULL;
		uint32_t SLM = mSLBitmap[FL] & (0xffffu << SL);
		if( SLM )
		{
			SL = (uint32_t)__builtin_ctz( SLM );
			return mBins[FL][SL];
		}
		if( FL + 1 >= FL_COUNT )
			return NULL;
		uint32_t FLM = mFLBitmap & (~(uint32_t)0 << (FL + 1));
		if( !FLM )
			return NULL;
		FL = (uint32_t)__builtin_ctz( FLM );
		SL = (uint32_t)__builtin_ctz( mSLBitmap[FL] );
		return mBins[FL][SL];
	}

	bool ContainsAddress( const void* Ptr ) const
	{
		if( !Ptr || !mBase )
			return false;
		uintptr_t Address = (uintptr_t)Ptr;
		uintptr_t Base = (uintptr_t)mBase;
		return Address >= Base && Address - Base >= HEADER_SIZE && Address - Base < mSize;
	}

	bool ContainsBlock( const FBlock* Block ) const
	{
		if( !Block || !mBase )
			return false;
		uintptr_t Address = (uintptr_t)Block;
		uintptr_t Base = (uintptr_t)mBase;
		return Address >= Base && Address - Base <= mSize - MinBlockSize() && ((Address - Base) & 7u) == 0;
	}

	void UpdatePeak()
	{
		if( mUsed > mPeak )
			mPeak = mUsed;
	}

public:
	FWiiHeap()
	: mBase(NULL), mSize(0), mUsed(0), mFree(0), mPeak(0), mFLBitmap(0)
	{
		memset( mSLBitmap, 0, sizeof(mSLBitmap) );
		memset( mBins, 0, sizeof(mBins) );
	}

	bool Init( void* Base, size_t Size )
	{
		mBase = NULL;
		mSize = mUsed = mFree = mPeak = mFLBitmap = 0;
		memset( mSLBitmap, 0, sizeof(mSLBitmap) );
		memset( mBins, 0, sizeof(mBins) );
		if( !Base || Size < MinBlockSize() )
			return false;
		uintptr_t Raw = (uintptr_t)Base;
		if( Raw > UINTPTR_MAX - 7u )
			return false;
		uintptr_t Aligned = (Raw + 7u) & ~(uintptr_t)7u;
		size_t Offset = (size_t)(Aligned - Raw);
		if( Size <= Offset )
			return false;
		Size = (Size - Offset) & ~(size_t)7u;
		if( Size > (size_t)(UINT32_MAX & ~7u) )
			Size = (size_t)(UINT32_MAX & ~7u);
		if( Size < MinBlockSize() )
			return false;
		mBase = (uint8_t*)Aligned;
		mSize = (uint32_t)Size;
		FBlock* First = (FBlock*)mBase;
		SetBlock( First, mSize, true );
		First->PrevSize = 0;
		mFree = mSize - HEADER_SIZE;
		InsertFree( First );
		return true;
	}

	void* Malloc( size_t Size )
	{
		if( !mBase || Size > (size_t)UINT32_MAX - HEADER_SIZE - 7u )
			return NULL;
		uint32_t Payload = AlignUp8( (uint32_t)Size );
		uint32_t Need = Payload + HEADER_SIZE;
		if( Need < MinBlockSize() )
			Need = MinBlockSize();
		uint32_t FL, SL;
		FBlock* Block = FindFit( Need, FL, SL );
		if( !Block )
			return NULL;
		uint32_t OldSize = BlockSize(Block);
		RemoveFree( Block );
		uint32_t Remainder = OldSize - Need;
		if( Remainder >= MinBlockSize() )
		{
			SetBlock( Block, Need, false );
			FBlock* Tail = (FBlock*)((uint8_t*)Block + Need);
			SetBlock( Tail, Remainder, true );
			Tail->PrevSize = Need;
			uint32_t NextOffset = (uint32_t)((uint8_t*)Block - mBase) + OldSize;
			if( NextOffset < mSize )
				((FBlock*)(mBase + NextOffset))->PrevSize = Remainder;
			InsertFree( Tail );
			mFree -= Need;
			mUsed += Need - HEADER_SIZE;
		}
		else
		{
			SetBlock( Block, OldSize, false );
			uint32_t NextOffset = (uint32_t)((uint8_t*)Block - mBase) + OldSize;
			if( NextOffset < mSize )
				((FBlock*)(mBase + NextOffset))->PrevSize = OldSize;
			mFree -= OldSize - HEADER_SIZE;
			mUsed += OldSize - HEADER_SIZE;
		}
		UpdatePeak();
		return (uint8_t*)Block + HEADER_SIZE;
	}

	void Free( void* Ptr )
	{
		if( !ContainsAddress(Ptr) )
			return;
		FBlock* Block = (FBlock*)((uint8_t*)Ptr - HEADER_SIZE);
		uint32_t Size = BlockSize(Block);
		if( IsFreeBlock(Block) || !Size || Size > mSize )
			return;
		mUsed -= Size - HEADER_SIZE;
		mFree += Size - HEADER_SIZE;
		SetBlock( Block, Size, true );
		uint32_t Offset = (uint32_t)((uint8_t*)Block - mBase);
		if( Block->PrevSize )
		{
			FBlock* Prev = (FBlock*)(mBase + Offset - Block->PrevSize);
			if( IsFreeBlock(Prev) )
			{
				RemoveFree( Prev );
				Size += BlockSize(Prev);
				Block = Prev;
				Offset = (uint32_t)((uint8_t*)Block - mBase);
				mFree += HEADER_SIZE;
			}
		}
		uint32_t NextOffset = Offset + Size;
		if( NextOffset < mSize )
		{
			FBlock* Next = (FBlock*)(mBase + NextOffset);
			if( IsFreeBlock(Next) )
			{
				RemoveFree( Next );
				Size += BlockSize(Next);
				mFree += HEADER_SIZE;
			}
		}
		SetBlock( Block, Size, true );
		uint32_t AfterOffset = Offset + Size;
		if( AfterOffset < mSize )
			((FBlock*)(mBase + AfterOffset))->PrevSize = Size;
		InsertFree( Block );
	}

	bool TryResizeInPlace( void* Ptr, size_t NewSize )
	{
		if( !ContainsAddress(Ptr) || !NewSize || NewSize > (size_t)UINT32_MAX - HEADER_SIZE - 7u )
			return false;
		FBlock* Block = (FBlock*)((uint8_t*)Ptr - HEADER_SIZE);
		if( IsFreeBlock(Block) )
			return false;
		uint32_t OldSize = BlockSize(Block);
		uint32_t Payload = AlignUp8( (uint32_t)NewSize );
		uint32_t Need = Payload + HEADER_SIZE;
		if( Need < MinBlockSize() )
			Need = MinBlockSize();
		if( Need <= OldSize )
		{
			uint32_t TailSize = OldSize - Need;
			if( TailSize < MinBlockSize() )
				return true;
			SetBlock( Block, Need, false );
			FBlock* Tail = (FBlock*)((uint8_t*)Block + Need);
			SetBlock( Tail, TailSize, true );
			Tail->PrevSize = Need;
			mUsed -= OldSize - Need;
			mFree += TailSize - HEADER_SIZE;
			uint32_t NextOffset = (uint32_t)((uint8_t*)Tail - mBase) + TailSize;
			if( NextOffset < mSize )
			{
				FBlock* Next = (FBlock*)(mBase + NextOffset);
				Next->PrevSize = TailSize;
				if( IsFreeBlock(Next) )
				{
					RemoveFree( Next );
					TailSize += BlockSize(Next);
					mFree += HEADER_SIZE;
					SetBlock( Tail, TailSize, true );
					if( NextOffset + BlockSize(Next) < mSize )
						((FBlock*)(mBase + NextOffset + BlockSize(Next)))->PrevSize = TailSize;
				}
			}
			InsertFree( Tail );
			return true;
		}
		uint32_t Offset = (uint32_t)((uint8_t*)Block - mBase);
		uint32_t NextOffset = Offset + OldSize;
		if( NextOffset >= mSize )
			return false;
		FBlock* Next = (FBlock*)(mBase + NextOffset);
		if( !IsFreeBlock(Next) )
			return false;
		uint32_t Combined = OldSize + BlockSize(Next);
		if( Combined < Need )
			return false;
		uint32_t FreeSize = BlockSize(Next);
		RemoveFree( Next );
		mFree -= FreeSize - HEADER_SIZE;
		uint32_t Remainder = Combined - Need;
		if( Remainder >= MinBlockSize() )
		{
			SetBlock( Block, Need, false );
			FBlock* Tail = (FBlock*)((uint8_t*)Block + Need);
			SetBlock( Tail, Remainder, true );
			Tail->PrevSize = Need;
			mFree += Remainder - HEADER_SIZE;
			uint32_t AfterOffset = Offset + Combined;
			if( AfterOffset < mSize )
				((FBlock*)(mBase + AfterOffset))->PrevSize = Remainder;
			InsertFree( Tail );
			mUsed += Need - OldSize;
		}
		else
		{
			SetBlock( Block, Combined, false );
			uint32_t AfterOffset = Offset + Combined;
			if( AfterOffset < mSize )
				((FBlock*)(mBase + AfterOffset))->PrevSize = Combined;
			mUsed += Combined - OldSize;
		}
		UpdatePeak();
		return true;
	}

	bool Owns( const void* Ptr ) const
	{
		return ContainsAddress(Ptr);
	}

	size_t UsableSize( const void* Ptr ) const
	{
		if( !ContainsAddress(Ptr) )
			return 0;
		const FBlock* Block = (const FBlock*)((const uint8_t*)Ptr - HEADER_SIZE);
		uint32_t Size = BlockSize(Block);
		return IsFreeBlock(Block) || Size < HEADER_SIZE || Size > mSize ? 0 : Size - HEADER_SIZE;
	}

	size_t Used() const { return mUsed; }
	size_t FreeBytes() const { return mFree; }
	size_t PeakUsed() const { return mPeak; }

	size_t LargestFree() const
	{
		uint32_t Largest = 0;
		for( uint32_t FL=0; FL<FL_COUNT; ++FL )
			for( uint32_t SL=0; SL<SL_COUNT; ++SL )
				for( FBlock* Block=mBins[FL][SL]; Block; Block=Links(Block)->Next )
					if( BlockSize(Block) > Largest )
						Largest = BlockSize(Block);
		return Largest > HEADER_SIZE ? Largest - HEADER_SIZE : 0;
	}

	bool Check()
	{
		if( !mBase || mSize < MinBlockSize() || ((uintptr_t)mBase & 7u) )
			return false;
		uint32_t Offset = 0, PrevSize = 0, UsedBytes = 0, FreeBytes = 0, PhysicalFree = 0;
		bool PrevFree = false;
		while( Offset < mSize )
		{
			if( mSize - Offset < HEADER_SIZE )
				return false;
			FBlock* Block = (FBlock*)(mBase + Offset);
			uint32_t Size = BlockSize(Block);
			if( (Block->SizeFlags & 6u) || Size < MinBlockSize() || (Size & 7u) || Size > mSize - Offset || Block->PrevSize != PrevSize )
				return false;
			bool Free = IsFreeBlock(Block);
			if( Free )
			{
				if( PrevFree )
					return false;
				FreeBytes += Size - HEADER_SIZE;
				++PhysicalFree;
			}
			else
				UsedBytes += Size - HEADER_SIZE;
			PrevFree = Free;
			PrevSize = Size;
			Offset += Size;
		}
		if( Offset != mSize || UsedBytes != mUsed || FreeBytes != mFree )
			return false;
		// Temporary marks make the free-list membership check linear.
		for( Offset=0; Offset<mSize; )
		{
			FBlock* Block = (FBlock*)(mBase + Offset);
			if( IsFreeBlock(Block) )
				Block->SizeFlags |= FLAG_CHECKED;
			Offset += BlockSize(Block);
		}
		uint32_t ListedFree = 0, FLMap = 0;
		bool Good = true;
		for( uint32_t FL=0; FL<FL_COUNT; ++FL )
		{
			uint16_t SLMap = 0;
			for( uint32_t SL=0; SL<SL_COUNT; ++SL )
			{
				FBlock* Prev = NULL;
				uint32_t Count = 0;
				for( FBlock* Block=mBins[FL][SL]; Block; )
				{
					if( ++Count > PhysicalFree || !ContainsBlock(Block) )
					{
						Good = false;
						break;
					}
					if( !(Block->SizeFlags & FLAG_CHECKED) || !IsFreeBlock(Block) )
					{
						Good = false;
						break;
					}
					FLinks* Node = Links(Block);
					FBlock* Next = Node->Next;
					if( Node->Prev != Prev )
						Good = false;
					Block->SizeFlags &= ~FLAG_CHECKED;
					uint32_t BlockFL, BlockSL;
					MapSize( BlockSize(Block), BlockFL, BlockSL );
					if( BlockFL != FL || BlockSL != SL )
						Good = false;
					Prev = Block;
					Block = Next;
				}
				if( Count )
				{
					SLMap |= (uint16_t)(1u << SL);
					ListedFree += Count;
				}
			}
			if( SLMap )
				FLMap |= (uint32_t)1u << FL;
			if( SLMap != mSLBitmap[FL] )
				Good = false;
		}
		if( ListedFree != PhysicalFree || FLMap != mFLBitmap )
			Good = false;
		for( Offset=0; Offset<mSize; )
		{
			FBlock* Block = (FBlock*)(mBase + Offset);
			if( IsFreeBlock(Block) && (Block->SizeFlags & FLAG_CHECKED) )
			{
				Good = false;
				Block->SizeFlags &= ~FLAG_CHECKED;
			}
			Offset += BlockSize(Block);
		}
		return Good;
	}
};

#endif
