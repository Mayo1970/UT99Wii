#ifndef _INC_GXTEXTURECONVERT
#define _INC_GXTEXTURECONVERT

#include <stddef.h>
#include <stdint.h>

enum EGXTextureFormat
{
	GXTF_CI8,
	GXTF_RGBA8
};

size_t GXTextureMipLevelSize( uint32_t Width, uint32_t Height, uint32_t Level, EGXTextureFormat Format );
size_t GXTextureMipLevelOffset( uint32_t Width, uint32_t Height, uint32_t Level, EGXTextureFormat Format );
size_t GXTextureMipChainSize( uint32_t Width, uint32_t Height, uint32_t Levels, EGXTextureFormat Format );
int GXTextureConvertCI8( const uint8_t* Source, uint32_t Width, uint32_t Height, uint8_t* Destination, size_t DestinationSize );
int GXTextureConvertBGRA7ToRGBA8( const uint8_t* Source, uint32_t Pitch, uint32_t UClamp, uint32_t VClamp, uint32_t Width, uint32_t Height, int ForceOpaqueAlpha, uint8_t* Destination, size_t DestinationSize );
int GXTextureConvertBGRA8( const uint8_t* Source, uint32_t Width, uint32_t Height, uint8_t* Destination, size_t DestinationSize );
void GXTextureConvertPaletteToTLUT( const uint8_t* PaletteRGBA, uint32_t PaletteColors, int Masked, uint16_t* Destination256 );

#endif
