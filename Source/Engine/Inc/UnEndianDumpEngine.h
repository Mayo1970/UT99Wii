#pragma once

#include "Engine.h"
#include "UnEndianDump.h"

ENGINE_API UBOOL appDumpEngineBulkObject( UObject* Object, FOutputDevice& Out );
ENGINE_API void appDumpEngineEndianSelfTest( FOutputDevice& Out );
