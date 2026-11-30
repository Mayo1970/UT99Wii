// Core.h has inline operators, so this file must not include it: these strong ones also catch libstdc++'s sized delete,
// which would send engine blocks to libc free().
#ifdef PLATFORM_WII

#include <stddef.h>

void* appWiiNew( size_t Size );
void appWiiDelete( void* Ptr );

void* operator new( size_t Size ) { return appWiiNew( Size ); }
void* operator new[]( size_t Size ) { return appWiiNew( Size ); }
void operator delete( void* Ptr ) noexcept { appWiiDelete( Ptr ); }
void operator delete[]( void* Ptr ) noexcept { appWiiDelete( Ptr ); }
void operator delete( void* Ptr, size_t ) noexcept { appWiiDelete( Ptr ); }
void operator delete[]( void* Ptr, size_t ) noexcept { appWiiDelete( Ptr ); }

#endif
