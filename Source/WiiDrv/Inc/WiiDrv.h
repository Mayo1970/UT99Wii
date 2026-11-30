#ifndef _INC_WIIDRV
#define _INC_WIIDRV

#include "Core.h"

class FOutputDeviceFile;

#ifdef WIIDRV_EXPORTS
#define WIIDRV_API DLL_EXPORT
#else
#define WIIDRV_API DLL_IMPORT
#endif

WIIDRV_API UBOOL WiiDrvInit( INT Argc, char** Argv );
WIIDRV_API const char* WiiDrvDataRoot();
WIIDRV_API void WiiDrvPump();
WIIDRV_API void WiiDrvUnmount();
WIIDRV_API void WiiDrvShutdown( FOutputDeviceFile* LogFile );
WIIDRV_API void WiiDrvLatchPower();
WIIDRV_API void WiiDrvLatchReset();
WIIDRV_API void WiiDrvLatchHome();

#ifdef UT99WII_DRV_TEST
WIIDRV_API void WiiDrvClearLatchesForTest();
#endif

#endif
