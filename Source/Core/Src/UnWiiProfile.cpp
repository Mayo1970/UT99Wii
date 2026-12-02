#include "Core.h"
#include "FWiiProfile.h"

#include <string.h>

FWiiProfileCounters G_WiiProfile;

namespace
{
	static DWORD GProfileScriptStart = 0;
	static INT GProfileDrawDepth = 0;
	// The outer draw owns nested work so upload and wait spans are removed only once.
	static DWORD GProfileDrawStart = 0;
	static DWORD GProfileDrawGPUWaitStart = 0;
	static DWORD GProfileDrawTexUploadStart = 0;
}

void WiiProfileScriptBegin()
{
	GProfileScriptStart = appCycles();
}

void WiiProfileScriptEnd()
{
	G_WiiProfile.ScriptCycles += appCycles() - GProfileScriptStart;
}

void WiiProfileResetFrame()
{
	memset( &G_WiiProfile, 0, sizeof(G_WiiProfile) );
}

FWiiProfileDrawScope::FWiiProfileDrawScope()
{
	++G_WiiProfile.DrawCalls;
	if( GProfileDrawDepth++==0 )
	{
		GProfileDrawStart = appCycles();
		GProfileDrawGPUWaitStart = G_WiiProfile.GPUWaitCycles;
		GProfileDrawTexUploadStart = G_WiiProfile.TexUploadCycles;
	}
}

FWiiProfileDrawScope::~FWiiProfileDrawScope()
{
	if( --GProfileDrawDepth==0 )
	{
		DWORD Elapsed = appCycles() - GProfileDrawStart;
		DWORD Excluded = (G_WiiProfile.GPUWaitCycles-GProfileDrawGPUWaitStart)
			+ (G_WiiProfile.TexUploadCycles-GProfileDrawTexUploadStart);
		G_WiiProfile.GXSubmitCycles += Elapsed>Excluded ? Elapsed-Excluded : 0;
	}
}

FWiiProfileTexUploadScope::FWiiProfileTexUploadScope()
	: StartCycles(appCycles())
	, StartGPUWaitCycles(G_WiiProfile.GPUWaitCycles)
{}

void FWiiProfileTexUploadScope::Commit( uint32_t Bytes )
{
	DWORD Elapsed = appCycles() - StartCycles;
	DWORD Wait = G_WiiProfile.GPUWaitCycles - StartGPUWaitCycles;
	G_WiiProfile.TexUploadCycles += Elapsed>Wait ? Elapsed-Wait : 0;
	++G_WiiProfile.TexUploads;
	G_WiiProfile.TexUploadBytes += Bytes;
}
