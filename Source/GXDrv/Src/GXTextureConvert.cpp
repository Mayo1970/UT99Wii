#include "GXTextureConvert.h"

#include <string.h>

static uint32_t GXTextureMipDimension( uint32_t Value, uint32_t Level )
{
	if( Level >= 32 )
		return 1;
	Value >>= Level;
	return Value ? Value : 1;
}

static int GXTextureRoundUp( uint32_t Value, uint32_t Tile, size_t& Result )
{
	if( !Value || Value > UINT32_MAX - (Tile - 1) )
		return 0;
	Result = (size_t)((Value + Tile - 1) / Tile) * Tile;
	return 1;
}

size_t GXTextureMipLevelSize( uint32_t Width, uint32_t Height, uint32_t Level, EGXTextureFormat Format )
{
	if( !Width || !Height )
		return 0;
	uint32_t TileWidth = Format == GXTF_CI8 ? 8 : 4;
	uint32_t TileHeight = 4;
	size_t PaddedWidth, PaddedHeight;
	if( !GXTextureRoundUp( GXTextureMipDimension(Width,Level), TileWidth, PaddedWidth ) ||
		!GXTextureRoundUp( GXTextureMipDimension(Height,Level), TileHeight, PaddedHeight ) )
		return 0;
	size_t TileBytes = Format == GXTF_CI8 ? 32 : 64;
	size_t Columns = PaddedWidth / TileWidth;
	size_t Rows = PaddedHeight / TileHeight;
	if( Rows && Columns > SIZE_MAX / Rows )
		return 0;
	size_t Tiles = Columns * Rows;
	return Tiles > SIZE_MAX / TileBytes ? 0 : Tiles * TileBytes;
}

size_t GXTextureMipLevelOffset( uint32_t Width, uint32_t Height, uint32_t Level, EGXTextureFormat Format )
{
	size_t Offset = 0;
	for( uint32_t i=0; i<Level; ++i )
	{
		size_t Size = GXTextureMipLevelSize( Width, Height, i, Format );
		if( !Size || Offset > SIZE_MAX - Size )
			return 0;
		Offset += Size;
	}
	return Offset;
}

size_t GXTextureMipChainSize( uint32_t Width, uint32_t Height, uint32_t Levels, EGXTextureFormat Format )
{
	size_t Total = 0;
	for( uint32_t i=0; i<Levels; ++i )
	{
		size_t Size = GXTextureMipLevelSize( Width, Height, i, Format );
		if( !Size || Total > SIZE_MAX - Size )
			return 0;
		Total += Size;
	}
	return Total;
}

int GXTextureConvertCI8( const uint8_t* Source, uint32_t Width, uint32_t Height, uint8_t* Destination, size_t DestinationSize )
{
	size_t Need = GXTextureMipLevelSize( Width, Height, 0, GXTF_CI8 );
	if( !Source || !Destination || !Need || DestinationSize < Need )
		return 0;
	uint8_t* Out = Destination;
	for( uint32_t TileY=0; TileY<Height; TileY+=4 )
	{
		const uint8_t* Rows[4];
		for( uint32_t i=0; i<4; ++i )
			Rows[i] = Source + (size_t)(TileY+i < Height ? TileY+i : Height-1) * Width;
		uint32_t TileX = 0;
		for( ; TileX+8<=Width; TileX+=8 )
			for( uint32_t i=0; i<4; ++i, Out+=8 )
				memcpy( Out, Rows[i]+TileX, 8 );
		if( TileX<Width )
			for( uint32_t i=0; i<4; ++i )
				for( uint32_t j=0; j<8; ++j )
					*Out++ = Rows[i][TileX+j < Width ? TileX+j : Width-1];
	}
	return 1;
}

static inline uint8_t GXTextureExpand7( uint8_t Value )
{
	Value = Value > 127 ? 127 : Value;
	return (uint8_t)((Value << 1) | (Value >> 6));
}

int GXTextureConvertBGRA7ToRGBA8( const uint8_t* Source, uint32_t Pitch, uint32_t UClamp, uint32_t VClamp, uint32_t Width, uint32_t Height, int ForceOpaqueAlpha, uint8_t* Destination, size_t DestinationSize )
{
	size_t Need = GXTextureMipLevelSize( Width, Height, 0, GXTF_RGBA8 );
	if( !Source || !Destination || !Need || DestinationSize < Need || !Pitch || !UClamp || !VClamp || UClamp > Pitch )
		return 0;
	uint32_t MaxX = (UClamp < Width ? UClamp : Width) - 1;
	uint32_t MaxY = (VClamp < Height ? VClamp : Height) - 1;
	uint8_t* Out = Destination;
	for( uint32_t TileY=0; TileY<Height; TileY+=4 )
		for( uint32_t TileX=0; TileX<Width; TileX+=4, Out+=64 )
			for( uint32_t i=0; i<16; ++i )
			{
				uint32_t X = TileX + (i & 3);
				uint32_t Y = TileY + (i >> 2);
				const uint8_t* Pixel = Source + ((size_t)(Y < MaxY ? Y : MaxY) * Pitch + (X < MaxX ? X : MaxX)) * 4;
				Out[i*2] = ForceOpaqueAlpha ? 255 : GXTextureExpand7(Pixel[3]);
				Out[i*2+1] = GXTextureExpand7( Pixel[2] );
				Out[i*2+32] = GXTextureExpand7( Pixel[1] );
				Out[i*2+33] = GXTextureExpand7( Pixel[0] );
			}
	return 1;
}

int GXTextureConvertBGRA8( const uint8_t* Source, uint32_t Width, uint32_t Height, uint8_t* Destination, size_t DestinationSize )
{
	size_t Need = GXTextureMipLevelSize( Width, Height, 0, GXTF_RGBA8 );
	if( !Source || !Destination || !Need || DestinationSize < Need )
		return 0;
	uint8_t* Out = Destination;
	for( uint32_t TileY=0; TileY<Height; TileY+=4 )
		for( uint32_t TileX=0; TileX<Width; TileX+=4, Out+=64 )
			for( uint32_t i=0; i<16; ++i )
			{
				uint32_t X = TileX + (i & 3);
				uint32_t Y = TileY + (i >> 2);
				const uint8_t* Pixel = Source + ((size_t)(Y < Height ? Y : Height-1) * Width + (X < Width ? X : Width-1)) * 4;
				Out[i*2] = Pixel[3];
				Out[i*2+1] = Pixel[2];
				Out[i*2+32] = Pixel[1];
				Out[i*2+33] = Pixel[0];
			}
	return 1;
}

static uint16_t GXTextureRGB565( uint8_t Red, uint8_t Green, uint8_t Blue )
{
	uint16_t R = (uint16_t)((Red * 31u + 127u) / 255u);
	uint16_t G = (uint16_t)((Green * 63u + 127u) / 255u);
	uint16_t B = (uint16_t)((Blue * 31u + 127u) / 255u);
	return (uint16_t)((R << 11) | (G << 5) | B);
}

static uint16_t GXTextureRGB5A3( uint8_t Red, uint8_t Green, uint8_t Blue )
{
	uint16_t R = (uint16_t)((Red * 31u + 127u) / 255u);
	uint16_t G = (uint16_t)((Green * 31u + 127u) / 255u);
	uint16_t B = (uint16_t)((Blue * 31u + 127u) / 255u);
	return (uint16_t)(0x8000u | (R << 10) | (G << 5) | B);
}

void GXTextureConvertPaletteToTLUT( const uint8_t* PaletteRGBA, uint32_t PaletteColors, int Masked, uint16_t* Destination256 )
{
	if( !Destination256 )
		return;
	for( uint32_t i=0; i<256; ++i )
	{
		if( Masked && i == 0 )
			Destination256[i] = 0x0000;
		else if( i >= PaletteColors || !PaletteRGBA )
			Destination256[i] = 0xffff;
		else
		{
			const uint8_t* Color = PaletteRGBA + i * 4;
			Destination256[i] = Masked ? GXTextureRGB5A3(Color[0],Color[1],Color[2]) : GXTextureRGB565(Color[0],Color[1],Color[2]);
		}
	}
}
