#include "Core.h"
#include "FWiiProfile.h"

#include <stdio.h>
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

extern "C" FILE* __real_fopen( const char* Path, const char* Mode );
extern "C" size_t __real_fread( void* Ptr, size_t Size, size_t Num, FILE* Handle );
extern "C" int __real_fseek( FILE* Handle, long Offset, int Whence );

extern "C" FILE* __wrap_fopen( const char* Path, const char* Mode )
{
	DWORD Start = appCycles();
	FILE* Handle = __real_fopen( Path, Mode );
	G_WiiProfile.FileIOCycles += appCycles() - Start;
	++G_WiiProfile.FileOpens;
	return Handle;
}

extern "C" size_t __wrap_fread( void* Ptr, size_t Size, size_t Num, FILE* Handle )
{
	DWORD Start = appCycles();
	size_t Ret = __real_fread( Ptr, Size, Num, Handle );
	G_WiiProfile.FileIOCycles += appCycles() - Start;
	++G_WiiProfile.FileReads;
	G_WiiProfile.FileReadBytes += Size*Num;
	return Ret;
}

extern "C" int __wrap_fseek( FILE* Handle, long Offset, int Whence )
{
	DWORD Start = appCycles();
	int Ret = __real_fseek( Handle, Offset, Whence );
	G_WiiProfile.FileIOCycles += appCycles() - Start;
	++G_WiiProfile.FileSeeks;
	return Ret;
}
