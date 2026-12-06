#ifndef WII_XMP_ALLOC_H
#define WII_XMP_ALLOC_H

#include <stdlib.h>
#include <string.h>

void* WiiXmpMalloc( size_t Size );
void* WiiXmpCalloc( size_t Count, size_t Size );
void* WiiXmpRealloc( void* Memory, size_t Size );
void WiiXmpFree( void* Memory );
char* WiiXmpStrdup( const char* Text );

#define malloc WiiXmpMalloc
#define calloc WiiXmpCalloc
#define realloc WiiXmpRealloc
#define free WiiXmpFree
#define strdup WiiXmpStrdup

// The loaders keep 16-bit samples little-endian unless this is set; the Wii plays them as noise.
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__==__ORDER_BIG_ENDIAN__ && !defined(WORDS_BIGENDIAN)
#define WORDS_BIGENDIAN 1
#endif

#endif
