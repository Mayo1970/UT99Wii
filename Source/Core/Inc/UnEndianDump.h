#pragma once

class FOutputDevice;
class UObject;
typedef UBOOL (*FEndianDumpBulkCallback)( UObject* Object, FOutputDevice& Out );
typedef void (*FEndianDumpSelfTestCallback)( FOutputDevice& Out );

CORE_API void appSetEndianDumpCallbacks( FEndianDumpBulkCallback BulkCallback, FEndianDumpSelfTestCallback SelfTestCallback );
CORE_API UBOOL appDumpPackageEndianTree( UObject* Package, FOutputDevice& Out );
// Loads each package and writes its dump to OutPath; UTW-8 compares the x86 and Wii files.
CORE_API UBOOL appEndianDumpPackages( const TCHAR* const* Files, INT Count, const TCHAR* OutPath );
