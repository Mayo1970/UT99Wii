#ifndef _INC_FWiiProfile
#define _INC_FWiiProfile

#include <stdint.h>

#ifdef WII_PROFILE

extern uint32_t appCycles();

struct FWiiProfileCounters
{
	uint32_t ScriptCycles;
	uint32_t GXSubmitCycles;
	uint32_t GPUWaitCycles;
	uint32_t VSyncWaitCycles;
	uint32_t TexUploadCycles;
	uint32_t TexUploads;
	uint32_t TexUploadBytes;
	uint32_t DrawCalls;
	uint32_t Presents;
	uint32_t MissedVSyncs;
	uint32_t Prims;
	uint32_t Verts;
	uint32_t TexObjs;
	uint32_t TLUTLoads;
	uint32_t TextureEvictions;
	uint32_t BoxTraces;
	uint32_t BoxPointChecks;
	uint32_t FileOpens;
	uint32_t FileReads;
	uint32_t FileReadBytes;
	uint32_t FileSeeks;
	uint32_t FileIOCycles;
};

extern FWiiProfileCounters G_WiiProfile;

void WiiProfileScriptBegin();
void WiiProfileScriptEnd();
void WiiProfileResetFrame();
#ifdef UT99WII_TRACE_VERIFY
void WiiTraceVerifyPrintSummary();
uint32_t WiiTraceVerifyMismatchCount();
#endif

class FWiiProfileDrawScope
{
public:
	FWiiProfileDrawScope();
	~FWiiProfileDrawScope();
private:
	FWiiProfileDrawScope( const FWiiProfileDrawScope& );
	FWiiProfileDrawScope& operator=( const FWiiProfileDrawScope& );
};

class FWiiProfileTexUploadScope
{
public:
	FWiiProfileTexUploadScope();
	void Commit( uint32_t Bytes );
private:
	uint32_t StartCycles;
	uint32_t StartGPUWaitCycles;
};

#define WII_PROFILE_DRAW_SCOPE FWiiProfileDrawScope WiiProfileDrawScope
#define WII_PROFILE_TIMER_START(Name) uint32_t Name = appCycles()
#define WII_PROFILE_GPU_WAIT_END(Name) do { G_WiiProfile.GPUWaitCycles += appCycles() - (Name); } while(0)
#define WII_PROFILE_VSYNC_WAIT_END(Name) do { G_WiiProfile.VSyncWaitCycles += appCycles() - (Name); } while(0)
#define WII_PROFILE_TEX_UPLOAD_SCOPE FWiiProfileTexUploadScope WiiProfileTexUploadScope
#define WII_PROFILE_GX_PRIMITIVE(Count) do { ++G_WiiProfile.Prims; G_WiiProfile.Verts += (Count); } while(0)
#define WII_PROFILE_GX_TEXOBJ() do { ++G_WiiProfile.TexObjs; } while(0)
#define WII_PROFILE_GX_TLUT() do { ++G_WiiProfile.TLUTLoads; } while(0)
#define WII_PROFILE_GX_EVICTION() do { ++G_WiiProfile.TextureEvictions; } while(0)

#else

#define WII_PROFILE_DRAW_SCOPE
#define WII_PROFILE_TIMER_START(Name)
#define WII_PROFILE_GPU_WAIT_END(Name)
#define WII_PROFILE_VSYNC_WAIT_END(Name)
#define WII_PROFILE_TEX_UPLOAD_SCOPE
#define WII_PROFILE_GX_PRIMITIVE(Count)
#define WII_PROFILE_GX_TEXOBJ()
#define WII_PROFILE_GX_TLUT()
#define WII_PROFILE_GX_EVICTION()

#endif

#endif
