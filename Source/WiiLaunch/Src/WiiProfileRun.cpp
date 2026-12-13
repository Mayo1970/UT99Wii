#include "Core.h"
#include "Engine.h"
#include "FWiiProfile.h"
#include "WiiDrv.h"
#include "FMallocWii.h"

#include <stdio.h>
#include <string.h>

#ifndef UT99WII_PROFILE_WINDOW
#define UT99WII_PROFILE_WINDOW 60
#endif

namespace
{
	struct FWiiProfileFrame
	{
		FLOAT FrameMs;
		FLOAT TickMs;
		FLOAT ScriptMs;
		FLOAT RenderMs;
		FLOAT GXMs;
		FLOAT GPUMs;
		FLOAT VSyncMs;
		FLOAT OtherMs;
		FLOAT TexMs;
		DWORD TexUploads;
		DWORD TexBytes;
		DWORD DrawCalls;
		DWORD Presents;
		DWORD MissedVSyncs;
		DWORD Prims;
		DWORD Verts;
		DWORD TexObjs;
		DWORD TLUTLoads;
		DWORD TextureEvictions;
		DWORD BoxTraces;
		DWORD BoxPointChecks;
		FLOAT FileMs;
		DWORD FileOpens;
		DWORD FileReads;
		DWORD FileReadBytes;
		DWORD FileSeeks;
	};

	struct FWiiProfileWindow
	{
		INT Count;
		DOUBLE Sum[9];
		DOUBLE TexUploads;
		DOUBLE TexBytes;
		DOUBLE DrawCalls;
		DOUBLE Prims;
		DOUBLE Verts;
		DOUBLE TexObjs;
		DOUBLE TLUTLoads;
		DOUBLE TextureEvictions;
		DOUBLE BoxTraces;
		DOUBLE BoxPointChecks;
		DOUBLE FileMs;
		DOUBLE FileReads;
		DOUBLE FileReadBytes;
		DOUBLE FileSeeks;
		DWORD Presents;
		DWORD MissedVSyncs;
		FWiiProfileFrame Worst;
		DWORD WorstAt;
	};

	static FWiiProfileWindow GProfileWindow;
	static ULevel* GProfileLastLevel = NULL;
	static UBOOL GProfileSummaryPrinted = 0;
	static DWORD GProfileMeasuredFrames = 0;
	static DOUBLE GProfileTotalFrameMs = 0.0;
	static FLOAT GProfileWorstFrameMs = 0.f;
	static DWORD GProfileTotalMissedVSyncs = 0;
	static DWORD GProfileOver16Frames = 0;
	static DWORD GProfileZeroMissedWindows = 0;
	static DWORD GProfileWindows = 0;
	static DOUBLE GProfileTotalTexUploads = 0.0;
	static DOUBLE GProfileTotalPrims = 0.0;
	static DOUBLE GProfileTotalVerts = 0.0;
	static DOUBLE GProfileTotalTexObjs = 0.0;
	static DOUBLE GProfileTotalTLUTLoads = 0.0;
	static DOUBLE GProfileTotalTextureEvictions = 0.0;
	static DOUBLE GProfileTotalBoxTraces = 0.0;
	static DOUBLE GProfileTotalBoxPointChecks = 0.0;
	static DWORD GProfileSpikeFrames = 0;
	static DWORD GProfileFrameSampleStart = 0;

	DWORD ProfileSampleIndex();

	static FLOAT ProfileMs( DWORD Cycles )
	{
		return (FLOAT)((DOUBLE)Cycles * GSecondsPerCycle * 1000.0);
	}

	static const TCHAR* ProfileMapName( ULevel* Level )
	{
		return Level && Level->GetOuter() ? Level->GetOuter()->GetName() : TEXT("None");
	}

	// The window report runs after a map change, when the old level can already be freed.
	static TCHAR GProfileLastMapName[64];
	static void ProfileSetLevel( ULevel* Level )
	{
		GProfileLastLevel = Level;
		appStrncpy( GProfileLastMapName, ProfileMapName(Level), ARRAY_COUNT(GProfileLastMapName) );
	}

	static void ClearProfileWindow()
	{
		appMemzero( &GProfileWindow, sizeof(GProfileWindow) );
	}

	static void PrintProfileWindow()
	{
		INT N = GProfileWindow.Count;
		DOUBLE D = N ? (DOUBLE)N : 1.0;
		DOUBLE AvgFrame = GProfileWindow.Sum[0] / D;
		DOUBLE FPS = AvgFrame>0.0 ? 1000.0 / AvgFrame : 0.0;
		const TCHAR* MapName = GProfileLastMapName;
		debugf( TEXT("PROF n=%d fps=%.1f frame=%.1f/%.1f tick=%.1f script=%.1f render=%.1f gx=%.1f gpu=%.1f vsync=%.1f other=%.1f tex=%.1f/%.0fK/%.1f draws=%.0f presents=%u missed=%u map=%s prims=%.1f verts=%.1f texobj=%.1f tlut=%.1f evict=%.1f traces=%.1f pchecks=%.1f file=%.1f/%.1f/%.0fK/%.1f"),
			N, FPS, AvgFrame, N ? GProfileWindow.Worst.FrameMs : 0.f,
			GProfileWindow.Sum[1]/D, GProfileWindow.Sum[2]/D, GProfileWindow.Sum[3]/D,
			GProfileWindow.Sum[4]/D, GProfileWindow.Sum[5]/D, GProfileWindow.Sum[6]/D,
			GProfileWindow.Sum[7]/D, GProfileWindow.TexUploads/D, GProfileWindow.TexBytes/D/1024.0,
			GProfileWindow.Sum[8]/D, GProfileWindow.DrawCalls/D, GProfileWindow.Presents,
			GProfileWindow.MissedVSyncs, MapName, GProfileWindow.Prims/D, GProfileWindow.Verts/D,
			GProfileWindow.TexObjs/D, GProfileWindow.TLUTLoads/D, GProfileWindow.TextureEvictions/D,
			GProfileWindow.BoxTraces/D, GProfileWindow.BoxPointChecks/D, GProfileWindow.FileReads/D,
			GProfileWindow.FileSeeks/D, GProfileWindow.FileReadBytes/D/1024.0, GProfileWindow.FileMs/D );
		if( N )
		{
			FWiiProfileFrame& W = GProfileWindow.Worst;
			debugf( TEXT("PROFWORST frame=%.1f at=%u tick=%.1f script=%.1f render=%.1f gx=%.1f gpu=%.1f vsync=%.1f other=%.1f tex=%u/%.0fK/%.1f draws=%u presents=%u missed=%u map=%s prims=%u verts=%u texobj=%u tlut=%u evict=%u traces=%u pchecks=%u file=%u/%u/%.0fK/%.1f"),
				W.FrameMs, GProfileWindow.WorstAt, W.TickMs, W.ScriptMs, W.RenderMs, W.GXMs,
				W.GPUMs, W.VSyncMs, W.OtherMs, W.TexUploads, W.TexBytes/1024.0, W.TexMs,
				W.DrawCalls, W.Presents, W.MissedVSyncs, MapName, W.Prims, W.Verts, W.TexObjs, W.TLUTLoads, W.TextureEvictions,
				W.BoxTraces, W.BoxPointChecks, W.FileReads, W.FileSeeks, W.FileReadBytes/1024.0, W.FileMs );
		}
	}

	static void FinishProfileWindow()
	{
		if( !GProfileWindow.Count )
			return;
		PrintProfileWindow();
		++GProfileWindows;
		if( !GProfileWindow.MissedVSyncs )
			++GProfileZeroMissedWindows;
		ClearProfileWindow();
	}

	static void AddProfileFrame( const FWiiProfileFrame& Frame, DWORD FrameNumber )
	{
		FWiiProfileWindow& W = GProfileWindow;
		W.Sum[0] += Frame.FrameMs;
		W.Sum[1] += Frame.TickMs;
		W.Sum[2] += Frame.ScriptMs;
		W.Sum[3] += Frame.RenderMs;
		W.Sum[4] += Frame.GXMs;
		W.Sum[5] += Frame.GPUMs;
		W.Sum[6] += Frame.VSyncMs;
		W.Sum[7] += Frame.OtherMs;
		W.Sum[8] += Frame.TexMs;
		W.TexUploads += Frame.TexUploads;
		W.TexBytes += Frame.TexBytes;
		W.DrawCalls += Frame.DrawCalls;
		W.Prims += Frame.Prims;
		W.Verts += Frame.Verts;
		W.TexObjs += Frame.TexObjs;
		W.TLUTLoads += Frame.TLUTLoads;
		W.TextureEvictions += Frame.TextureEvictions;
		W.BoxTraces += Frame.BoxTraces;
		W.BoxPointChecks += Frame.BoxPointChecks;
		W.FileMs += Frame.FileMs;
		W.FileReads += Frame.FileReads;
		W.FileReadBytes += Frame.FileReadBytes;
		W.FileSeeks += Frame.FileSeeks;
		W.Presents += Frame.Presents;
		W.MissedVSyncs += Frame.MissedVSyncs;
		if( !W.Count || Frame.FrameMs>W.Worst.FrameMs )
		{
			W.Worst = Frame;
			W.WorstAt = FrameNumber;
		}
		++W.Count;
	}

	// s0/s1 bound this frame's CPU samples in prof_samples.bin for tools/prof_report.py.
	static void PrintProfileSpike( const FWiiProfileFrame& F, DWORD FrameNumber )
	{
		++GProfileSpikeFrames;
		debugf( TEXT("PROFSPIKE frame=%.1f at=%u tick=%.1f script=%.1f render=%.1f gx=%.1f gpu=%.1f other=%.1f tex=%u/%.0fK/%.1f file=%u/%u/%u/%.0fK/%.1f draws=%u evict=%u map=%s s0=%u s1=%u"),
			F.FrameMs, FrameNumber, F.TickMs, F.ScriptMs, F.RenderMs, F.GXMs, F.GPUMs, F.OtherMs,
			F.TexUploads, F.TexBytes/1024.0, F.TexMs, F.FileOpens, F.FileReads, F.FileSeeks, F.FileReadBytes/1024.0, F.FileMs,
			F.DrawCalls, F.TextureEvictions, GProfileLastMapName, GProfileFrameSampleStart, ProfileSampleIndex() );
	}
}

void WiiProfileStartup()
{
	INT EmptyCycles = 0;
	DWORD Start = appCycles();
	for( INT i=0; i<1000; ++i )
	{
		clock( EmptyCycles );
		unclock( EmptyCycles );
	}
	DWORD Cost = appCycles() - Start;
	debugf( TEXT("PROFOVERHEAD pairs=1000 cycles=%u per=%.2f"), Cost, Cost/1000.f );
	WiiProfileResetFrame();
	ProfileSetLevel( NULL );
	GProfileSummaryPrinted = 0;
	GProfileMeasuredFrames = 0;
	GProfileTotalFrameMs = 0.0;
	GProfileWorstFrameMs = 0.f;
	GProfileTotalMissedVSyncs = 0;
	GProfileOver16Frames = 0;
	GProfileZeroMissedWindows = 0;
	GProfileWindows = 0;
	GProfileTotalTexUploads = 0.0;
	GProfileTotalPrims = 0.0;
	GProfileTotalVerts = 0.0;
	GProfileTotalTexObjs = 0.0;
	GProfileTotalTLUTLoads = 0.0;
	GProfileTotalTextureEvictions = 0.0;
	GProfileTotalBoxTraces = 0.0;
	GProfileTotalBoxPointChecks = 0.0;
	GProfileSpikeFrames = 0;
	GProfileFrameSampleStart = 0;
	ClearProfileWindow();
}

void WiiProfileBeginFrames( UEngine* Engine )
{
	UGameEngine* Game = Cast<UGameEngine>( Engine );
	ProfileSetLevel( Game ? Game->GLevel : NULL );
	WiiProfileResetFrame();
}

void WiiProfileFrame( UEngine* Engine, DWORD FrameCycles, DWORD FrameNumber )
{
	UGameEngine* Game = Cast<UGameEngine>( Engine );
	ULevel* Level = Game ? Game->GLevel : NULL;
	FWiiProfileCounters C = G_WiiProfile;
	UBOOL LevelChanged = Level != GProfileLastLevel;
	if( LevelChanged || (DOUBLE)FrameCycles*GSecondsPerCycle>1.0 )
	{
		FinishProfileWindow();
		ProfileSetLevel( Level );
		DWORD DiscCalls, DiscSectors;
		FLOAT DiscMs;
		WiiDrvDiscReadStats( DiscCalls, DiscSectors, DiscMs );
		debugf( TEXT("PROFLOAD ms=%.1f map=%s disc calls=%u sectors=%u disc ms=%.1f"), ProfileMs(FrameCycles), ProfileMapName(Level), DiscCalls, DiscSectors, DiscMs );
		WiiProfileResetFrame();
		GProfileFrameSampleStart = ProfileSampleIndex();
		return;
	}
	GProfileLastLevel = Level;

	DWORD TickCycles = Game ? (DWORD)Max(Game->TickCycles,0) : 0;
	DWORD ClientCycles = Game ? (DWORD)Max(Game->ClientCycles,0) : 0;
	DWORD RenderCycles = ClientCycles;
	DWORD RenderCost = C.GXSubmitCycles + C.GPUWaitCycles + C.VSyncWaitCycles + C.TexUploadCycles;
	RenderCycles = RenderCycles>RenderCost ? RenderCycles-RenderCost : 0;
	FWiiProfileFrame Frame;
	Frame.FrameMs = ProfileMs( FrameCycles );
	Frame.TickMs = ProfileMs( Game ? (DWORD)Max(Game->GameCycles,0) : 0 );
	Frame.ScriptMs = ProfileMs( C.ScriptCycles );
	Frame.RenderMs = ProfileMs( RenderCycles );
	Frame.GXMs = ProfileMs( C.GXSubmitCycles );
	Frame.GPUMs = ProfileMs( C.GPUWaitCycles );
	Frame.VSyncMs = ProfileMs( C.VSyncWaitCycles );
	Frame.OtherMs = ProfileMs( FrameCycles>TickCycles ? FrameCycles-TickCycles : 0 );
	Frame.TexMs = ProfileMs( C.TexUploadCycles );
	Frame.TexUploads = C.TexUploads;
	Frame.TexBytes = C.TexUploadBytes;
	Frame.DrawCalls = C.DrawCalls;
	Frame.Presents = C.Presents;
	Frame.MissedVSyncs = C.MissedVSyncs;
	Frame.Prims = C.Prims;
	Frame.Verts = C.Verts;
	Frame.TexObjs = C.TexObjs;
	Frame.TLUTLoads = C.TLUTLoads;
	Frame.TextureEvictions = C.TextureEvictions;
	Frame.BoxTraces = C.BoxTraces;
	Frame.BoxPointChecks = C.BoxPointChecks;
	Frame.FileMs = ProfileMs( C.FileIOCycles );
	Frame.FileOpens = C.FileOpens;
	Frame.FileReads = C.FileReads;
	Frame.FileReadBytes = C.FileReadBytes;
	Frame.FileSeeks = C.FileSeeks;
	AddProfileFrame( Frame, FrameNumber );
	if( Frame.FrameMs>50.f )
		PrintProfileSpike( Frame, FrameNumber );
	GProfileTotalMissedVSyncs += C.MissedVSyncs;
	GProfileTotalTexUploads += C.TexUploads;
	GProfileTotalPrims += C.Prims;
	GProfileTotalVerts += C.Verts;
	GProfileTotalTexObjs += C.TexObjs;
	GProfileTotalTLUTLoads += C.TLUTLoads;
	GProfileTotalTextureEvictions += C.TextureEvictions;
	GProfileTotalBoxTraces += C.BoxTraces;
	GProfileTotalBoxPointChecks += C.BoxPointChecks;
	++GProfileMeasuredFrames;
	GProfileTotalFrameMs += Frame.FrameMs;
	if( Frame.FrameMs>GProfileWorstFrameMs )
		GProfileWorstFrameMs = Frame.FrameMs;
	if( Frame.FrameMs>16.7f )
		++GProfileOver16Frames;
	if( GProfileWindow.Count>=UT99WII_PROFILE_WINDOW )
		FinishProfileWindow();
	WiiProfileResetFrame();
	GProfileFrameSampleStart = ProfileSampleIndex();
}

void WiiProfilePrintCurrentWindow()
{
	PrintProfileWindow();
}

DWORD WiiProfileGetMeasuredFrames()
{
	return GProfileMeasuredFrames;
}

void WiiProfilePrintSummary()
{
	if( GProfileSummaryPrinted )
		return;
	FinishProfileWindow();
	DOUBLE OverPercent = GProfileMeasuredFrames ? 100.0*GProfileOver16Frames/GProfileMeasuredFrames : 0.0;
	DOUBLE ZeroPercent = GProfileWindows ? 100.0*GProfileZeroMissedWindows/GProfileWindows : 0.0;
	DOUBLE Average = GProfileMeasuredFrames ? GProfileTotalFrameMs/GProfileMeasuredFrames : 0.0;
	DOUBLE D = GProfileMeasuredFrames ? (DOUBLE)GProfileMeasuredFrames : 1.0;
	debugf( TEXT("PROFSUM frames=%u avg=%.1f worst=%.1f missed=%u over16=%.1f%% zero_missed_windows=%u/%u/%.1f%% spikes50=%u prims=%.1f verts=%.1f texobj=%.1f tlut=%.1f evict=%.1f tex=%.1f traces=%.1f pchecks=%.1f"),
		GProfileMeasuredFrames, Average, GProfileWorstFrameMs, GProfileTotalMissedVSyncs,
		OverPercent, GProfileZeroMissedWindows, GProfileWindows, ZeroPercent, GProfileSpikeFrames,
		GProfileTotalPrims/D, GProfileTotalVerts/D, GProfileTotalTexObjs/D, GProfileTotalTLUTLoads/D,
		GProfileTotalTextureEvictions/D, GProfileTotalTexUploads/D,
		GProfileTotalBoxTraces/D, GProfileTotalBoxPointChecks/D );
	if( GProfileLastLevel && GProfileLastLevel->Model )
	{
		UModel* Model = GProfileLastLevel->Model;
		debugf( TEXT("TRACECACHE map=%s bytes=%u leaves=%u hulls=%u edges=%u"), ProfileMapName(GProfileLastLevel),
			Model->WiiCollisionCacheBytes, Model->WiiCollisionCacheLeaves, Model->WiiCollisionCacheHulls, Model->WiiCollisionCacheEdges );
	}
#ifdef UT99WII_TRACE_VERIFY
	WiiTraceVerifyPrintSummary();
#endif
	GProfileSummaryPrinted = 1;
}

#ifdef UT99WII_PROFILE_RUN

#include <tuxedo/thread.h>
#include <tuxedo/tick.h>

#ifndef UT99WII_PROFILE_MAP
#define UT99WII_PROFILE_MAP "DM-Deck16]["
#endif

namespace
{
	static DOUBLE GProfileRunWaitStart = 0.0;
	static DOUBLE GProfileRunStart = 0.0;
	static DOUBLE GProfileLastBotChange = 0.0;
	static UBOOL GProfileRunLoaded = 0;
	static UBOOL GProfileRunComplete = 0;
	static const TCHAR* GProfileRunFailure = NULL;
	static UClass* GProfileBotClass = NULL;
	static INT GProfileLastBotIndex = INDEX_NONE;
	static TCHAR GProfileExpectedMap[128];

	static const TCHAR* ProfileGameClass( const TCHAR* Map )
	{
		if( appStrnicmp(Map,TEXT("CTF-"),4)==0 ) return TEXT("Botpack.CTFGame");
		if( appStrnicmp(Map,TEXT("DOM-"),4)==0 ) return TEXT("Botpack.Domination");
		if( appStrnicmp(Map,TEXT("AS-"),3)==0 ) return TEXT("Botpack.Assault");
		return TEXT("Botpack.DeathMatchPlus");
	}
#ifdef UT99WII_PROFILE_CYCLE
	// Map cycle (long session): each map plays UT99WII_PROFILE_SECONDS, then the next one opens.
	static const ANSICHAR* GProfileCycleNext = UT99WII_PROFILE_CYCLE;
	static INT GProfileCycleLoads = 0;
	// Free memory at each map change: a long session must not lose memory map after map.
	static void ProfileCycleReport( const TCHAR* When )
	{
		debugf( TEXT("PROFCYCLEREPORT %s"), When );
		appWiiMemLog( *GLog, When );
	}

	static UBOOL ProfileCycleOpenNext( UGameEngine* Game )
	{
		if( !*GProfileCycleNext || !Game->Client || !Game->Client->Viewports.Num() )
			return 0;
		INT Len = 0;
		while( GProfileCycleNext[Len] && GProfileCycleNext[Len]!=',' && Len<ARRAY_COUNT(GProfileExpectedMap)-1 )
		{
			GProfileExpectedMap[Len] = FromAnsi(GProfileCycleNext[Len]);
			Len++;
		}
		GProfileExpectedMap[Len] = 0;
		GProfileCycleNext += Len;
		if( *GProfileCycleNext==',' )
			GProfileCycleNext++;
		GProfileCycleLoads++;
		ProfileCycleReport( TEXT("before-open") );
		debugf( TEXT("PROFCYCLE load=%i map=%s"), GProfileCycleLoads, GProfileExpectedMap );
		Game->Client->Viewports(0)->Exec( *FString::Printf(TEXT("open %s?Game=%s?TimeLimit=0?FragLimit=0"),
			GProfileExpectedMap, ProfileGameClass(GProfileExpectedMap)), *GLog );
		return 1;
	}
#endif

	// Statistical CPU sampler: a decrementer tick task reads the interrupted thread's saved context.
	enum { SAMPLE_WORDS=16, SAMPLE_FRAMES=SAMPLE_WORDS-3, SAMPLE_WALK=96 };
	static KTickTask GSampleTask;
	static DWORD* GSamples = NULL;
	static volatile DWORD GSampleCount = 0;
	static DWORD GSampleMax = 0;
	static UBOOL GSampling = 0;
	static UBOOL GSampleStarted = 0;

	static inline UBOOL SampleValidRam( DWORD A )
	{
		return !(A&3) && ((A>=0x80000000u && A<0x81800000u) || (A>=0x90000000u && A<0x94000000u));
	}

	static void SampleTick( KTickTask* )
	{
		DWORD N = GSampleCount;
		if( N>=GSampleMax )
			return;
		KThread* T = KThreadGetSelf();
		DWORD* Out = GSamples + N*SAMPLE_WORDS;
		Out[0] = (DWORD)(uintptr_t)T;
		Out[1] = T->ctx.pc;
		Out[2] = T->ctx.lr;
		DWORD Sp = T->ctx.gpr[1];
		INT i = 0;
		// Recursion (BSP walks) repeats one return address; keep it once so the callers fit.
		for( INT Depth=0; i<SAMPLE_FRAMES && Depth<SAMPLE_WALK && SampleValidRam(Sp); Depth++ )
		{
			DWORD Next = *(DWORD*)Sp;
			if( !SampleValidRam(Next) || Next<=Sp )
				break;
			DWORD Ret = *(DWORD*)(Next+4);
			if( !i || Out[2+i]!=Ret )
				Out[3+i++] = Ret;
			Sp = Next;
		}
		while( i<SAMPLE_FRAMES )
			Out[3+i++] = 0;
		GSampleCount = N+1;
	}

	static void SampleStart()
	{
		GSampleMax = UT99WII_PROFILE_SECONDS*1100;
		GSamples = (DWORD*)appMalloc( GSampleMax*SAMPLE_WORDS*sizeof(DWORD), TEXT("ProfileSamples") );
		GSampleCount = 0;
		// 1.009 ms: not a divisor of the 16.7 ms frame, so samples do not lock to one phase.
		u64 Period = PPCUsToTicks(1009);
		KTickTaskStart( &GSampleTask, SampleTick, Period, Period );
		GSampling = 1;
		GSampleStarted = 1;
	}

	static void SampleStop()
	{
		if( !GSampling )
			return;
		KTickTaskStop( &GSampleTask );
		GSampling = 0;
		FArchive* Ar = GFileManager->CreateFileWriter( TEXT("prof_samples.bin") );
		if( Ar )
		{
			Ar->Serialize( GSamples, GSampleCount*SAMPLE_WORDS*sizeof(DWORD) );
			delete Ar;
		}
		debugf( TEXT("PROFSAMPLES count=%u main=%08x written=%i"), (unsigned)GSampleCount, (DWORD)(uintptr_t)KThreadGetSelf(), Ar!=NULL );
		appFree( GSamples );
		GSamples = NULL;
	}

	DWORD ProfileSampleIndex()
	{
		return GSampling ? GSampleCount : 0;
	}

	static UBOOL ProfileRunMapLoaded( UGameEngine* Game )
	{
		if( !Game || !Game->GLevel || !Game->GLevel->GetOuter() )
			return 0;
		return appStricmp( Game->GLevel->GetOuter()->GetName(), GProfileExpectedMap )==0;
	}

	static void ProfileRunChooseBot( UGameEngine* Game, DOUBLE Now )
	{
		if( !Game || !Game->GLevel || !Game->GLevel->Actors.Num() || !GProfileBotClass
		|| !Game->Client || !Game->Client->Viewports.Num() )
			return;
		if( !Game->Client->Viewports(0)->Actor )
			return;
		INT Count = Game->GLevel->Actors.Num();
		for( INT Offset=1; Offset<=Count; ++Offset )
		{
			INT Index = (GProfileLastBotIndex + Offset) % Count;
			APawn* Pawn = Cast<APawn>( Game->GLevel->Actors(Index) );
			if( Pawn && !Pawn->bDeleteMe && Pawn->Health>0 && Pawn->IsA(GProfileBotClass) )
			{
				Game->Client->Viewports(0)->Actor->ViewTarget = Pawn;
				GProfileLastBotIndex = Index;
				break;
			}
		}
		GProfileLastBotChange = Now;
	}
}

const TCHAR* WiiProfileRunStartupCommandLine()
{
	static TCHAR CommandLine[512];
	appSprintf( CommandLine, TEXT("%s?Game=%s?TimeLimit=0?FragLimit=0 INI=UnrealTournament.ini USERINI=User.ini"),
		appFromAnsi(UT99WII_PROFILE_MAP), ProfileGameClass(appFromAnsi(UT99WII_PROFILE_MAP)) );
	return CommandLine;
}

void appWiiSqrtSelfTest();

void WiiProfileRunInit( UEngine* Engine )
{
	appWiiSqrtSelfTest();
	GProfileRunWaitStart = appSeconds();
	GProfileRunStart = 0.0;
	GProfileLastBotChange = 0.0;
	GProfileRunLoaded = 0;
	GProfileRunComplete = 0;
	GProfileRunFailure = NULL;
	GProfileLastBotIndex = INDEX_NONE;
	appStrncpy( GProfileExpectedMap, appFromAnsi(UT99WII_PROFILE_MAP), ARRAY_COUNT(GProfileExpectedMap) );
	GProfileBotClass = UObject::StaticLoadClass( APawn::StaticClass(), NULL, TEXT("Botpack.Bot"), NULL, LOAD_NoWarn, NULL );
	if( Engine && Engine->Client && Engine->Client->Viewports.Num() && Engine->Client->Viewports(0)->Actor )
		Engine->Client->Viewports(0)->Actor->bReadyToPlay = 1;
}

UBOOL WiiProfileRunTick( UEngine* Engine )
{
	DOUBLE Now = appSeconds();
	UGameEngine* Game = Cast<UGameEngine>( Engine );
	if( !GProfileRunLoaded )
	{
		if( ProfileRunMapLoaded(Game) )
		{
			GProfileRunLoaded = 1;
			GProfileRunStart = Now;
#ifdef UT99WII_PROFILE_CYCLE
			ProfileCycleReport( TEXT("after-load") );
#endif
			GProfileLastBotChange = Now-5.0;
			if( Game->Client && Game->Client->Viewports.Num() && Game->Client->Viewports(0)->Actor )
				Game->Client->Viewports(0)->Actor->bReadyToPlay = 1;
		}
		else if( Now-GProfileRunWaitStart>120.0 )
		{
			GProfileRunFailure = TEXT("map_not_loaded");
			return 1;
		}
		else
			return 0;
	}
	if( GIsCriticalError )
	{
		GProfileRunFailure = TEXT("engine_error");
		return 1;
	}
#ifdef UT99WII_PROFILE_CYCLE
	// The sampler buffer would change the heap being measured.
	if( Now-GProfileRunStart >= UT99WII_PROFILE_SECONDS && ProfileCycleOpenNext(Game) )
	{
		GProfileRunLoaded = 0;
		GProfileRunWaitStart = appSeconds();
		return 0;
	}
#elif !defined(UT99WII_PROFILE_NOSAMPLE)
	// Skip the precache frame and the first spawns.
	if( !GSampleStarted && Now-GProfileRunStart>=3.0 )
		SampleStart();
#endif
	if( Now-GProfileRunStart >= UT99WII_PROFILE_SECONDS )
	{
		SampleStop();
		GProfileRunComplete = 1;
		return 1;
	}
	if( Now-GProfileLastBotChange >= 5.0 )
		ProfileRunChooseBot( Game, Now );
	return 0;
}

void WiiProfileRunFinish()
{
#ifdef UT99WII_TRACE_VERIFY
	if( !GProfileRunFailure && WiiTraceVerifyMismatchCount() )
		GProfileRunFailure = TEXT("trace_verify_mismatches");
#endif
	if( !GProfileRunFailure && !GProfileRunLoaded )
		GProfileRunFailure = TEXT("map_not_loaded");
	if( !GProfileRunFailure && !GProfileRunComplete )
		GProfileRunFailure = TEXT("benchmark_interrupted");
	if( !GProfileRunFailure && !WiiProfileGetMeasuredFrames() )
		GProfileRunFailure = TEXT("no_frame_measured");
	if( GProfileRunFailure )
		printf( "UTW_PROF FAIL: %s\n", appToAnsi(GProfileRunFailure) );
	else
		printf( "UTW_PROF PASS\n" );
}

#else

namespace
{
	DWORD ProfileSampleIndex()
	{
		return 0;
	}
}

#endif
