#pragma once

CORE_API UBOOL appDumpPackageEndianTree( UObject* Package, FOutputDevice& Out );
// Loads each package and writes its dump to OutPath; UTW-8 compares the x86 and Wii files.
CORE_API UBOOL appEndianDumpPackages( const TCHAR* const* Files, INT Count, const TCHAR* OutPath );
