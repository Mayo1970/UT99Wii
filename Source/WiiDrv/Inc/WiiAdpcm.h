#ifndef _INC_WIIADPCM
#define _INC_WIIADPCM

// Mono IMA ADPCM sound storage. Each block of 256 frames is 132 bytes: the first frame
// (native SWORD), its step index, a pad byte, then 255 4-bit codes, low nibble first.
#define WII_ADPCM_BLOCK_FRAMES 256
#define WII_ADPCM_BLOCK_BYTES 132

static const INT WiiAdpcmSteps[89] =
{
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
	337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
	15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const INT WiiAdpcmIndexSteps[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

inline DWORD WiiAdpcmBytes( DWORD Frames )
{
	return (Frames + WII_ADPCM_BLOCK_FRAMES - 1) / WII_ADPCM_BLOCK_FRAMES * WII_ADPCM_BLOCK_BYTES;
}

inline INT WiiAdpcmDecodeCode( INT Code, INT& Predictor, INT& Index )
{
	INT Step = WiiAdpcmSteps[Index];
	INT Diff = Step >> 3;
	if( Code & 4 ) Diff += Step;
	if( Code & 2 ) Diff += Step >> 1;
	if( Code & 1 ) Diff += Step >> 2;
	Predictor = Code & 8 ? Predictor - Diff : Predictor + Diff;
	Predictor = Predictor < -32768 ? -32768 : Predictor > 32767 ? 32767 : Predictor;
	Index += WiiAdpcmIndexSteps[Code & 7];
	Index = Index < 0 ? 0 : Index > 88 ? 88 : Index;
	return Predictor;
}

// Source is WAV data: unsigned 8-bit or little-endian 16-bit mono.
inline INT WiiAdpcmReadWave( const BYTE* Source, DWORD Bits, DWORD Frame )
{
	if( Bits == 8 )
		return ((INT)Source[Frame] - 128) * 256;
	return (SWORD)(Source[Frame*2] | (Source[Frame*2+1] << 8));
}

inline void WiiAdpcmEncode( const BYTE* Source, DWORD Bits, DWORD Frames, BYTE* Dest )
{
	INT Index = 0;
	for( DWORD Base=0; Base<Frames; Base+=WII_ADPCM_BLOCK_FRAMES, Dest+=WII_ADPCM_BLOCK_BYTES )
	{
		DWORD Count = Frames-Base < WII_ADPCM_BLOCK_FRAMES ? Frames-Base : WII_ADPCM_BLOCK_FRAMES;
		INT Predictor = WiiAdpcmReadWave( Source, Bits, Base );
		*(SWORD*)Dest = (SWORD)Predictor;
		Dest[2] = (BYTE)Index;
		Dest[3] = 0;
		BYTE* Codes = Dest + 4;
		for( INT i=0; i<WII_ADPCM_BLOCK_BYTES-4; ++i )
			Codes[i] = 0;
		for( DWORD k=1; k<Count; ++k )
		{
			INT Diff = WiiAdpcmReadWave( Source, Bits, Base+k ) - Predictor;
			INT Step = WiiAdpcmSteps[Index];
			INT Code = 0;
			if( Diff < 0 ) { Code = 8; Diff = -Diff; }
			if( Diff >= Step ) { Code |= 4; Diff -= Step; }
			Step >>= 1;
			if( Diff >= Step ) { Code |= 2; Diff -= Step; }
			Step >>= 1;
			if( Diff >= Step ) Code |= 1;
			WiiAdpcmDecodeCode( Code, Predictor, Index );
			Codes[(k-1)>>1] |= (BYTE)(k & 1 ? Code : Code << 4);
		}
	}
}

inline void WiiAdpcmDecodeBlock( const BYTE* Block, DWORD Count, SWORD* Out )
{
	INT Predictor = *(const SWORD*)Block;
	INT Index = Block[2];
	const BYTE* Codes = Block + 4;
	Out[0] = (SWORD)Predictor;
	for( DWORD k=1; k<Count; ++k )
	{
		BYTE Byte = Codes[(k-1)>>1];
		Out[k] = (SWORD)WiiAdpcmDecodeCode( k & 1 ? Byte & 15 : Byte >> 4, Predictor, Index );
	}
}

#endif
