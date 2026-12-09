#include "WiiVideo.h"
#ifdef WII_PROFILE
#include "FWiiProfile.h"
#endif

#include <gccore.h>
#include <ogc/color.h>
#include <ogc/conf.h>
#include <ogc/console.h>
#include <ogc/system.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WII_VIDEO_FIFO_BYTES (256 * 1024)

static GXRModeObj GVideoMode;
static void* GFramebuffers[2] = { NULL, NULL };
static void* GVideoFifo = NULL;
static int GVideoInitialized = 0;
static int GGXStarted = 0;
static int GWidescreen = 0;
static int GLogicalWidth = 640;
static int GLogicalHeight = 480;
static int GSafeArea = 0;
static int GSafeX = 0;
static int GSafeY = 0;
static int GSafeWidth = 640;
static int GSafeHeight = 480;
static int GBackFramebuffer = 1;
static int GPresentedFrames = 0;
static int GXfbFrames[2] = { 0, 0 };
static char GStatusLine[256];
static volatile u32 GRetraceCount = 0;
static u32 GFlipRetrace = 0;
static int GFlipPending = 0;
#ifdef WII_PROFILE
static u32 GProfileLastRetrace = 0;
static int GProfileHaveRetrace = 0;
#endif

// libogc has no retrace counter getter, so the VI interrupt hands it over.
static void WiiVideoRetrace( u32 RetraceCount )
{
	GRetraceCount = RetraceCount;
}

static int ClampSafeArea( int Percent )
{
	if( Percent < 0 )
		return 0;
	if( Percent > 15 )
		return 15;
	return Percent;
}

static void UpdateSafeAreaRect()
{
	int EfbWidth = GVideoInitialized ? GVideoMode.fbWidth : 640;
	int EfbHeight = GVideoInitialized ? GVideoMode.efbHeight : 480;
	int InsetX = ((EfbWidth * GSafeArea) / 100) & ~1;
	int InsetY = ((EfbHeight * GSafeArea) / 100) & ~1;
	GSafeX = InsetX;
	GSafeY = InsetY;
	GSafeWidth = (EfbWidth - 2 * InsetX) & ~1;
	GSafeHeight = (EfbHeight - 2 * InsetY) & ~1;
}

int WiiVideoInit(void)
{
	if( GVideoInitialized )
		return 1;

	VIDEO_Init();
	GXRModeObj* PreferredMode = VIDEO_GetPreferredMode( NULL );
	if( !PreferredMode )
		return 0;

	GVideoMode = *PreferredMode;
	GVideoMode.viWidth = 704;
	GVideoMode.viXOrigin = (720 - 704) / 2;
	GWidescreen = CONF_GetAspectRatio() == CONF_ASPECT_16_9;
	GLogicalWidth = GWidescreen ? 854 : 640;
	GLogicalHeight = 480;

	void* Framebuffer0 = SYS_AllocateFramebuffer( &GVideoMode );
	void* Framebuffer1 = SYS_AllocateFramebuffer( &GVideoMode );
	if( !Framebuffer0 || !Framebuffer1 )
	{
		free( Framebuffer0 );
		free( Framebuffer1 );
		return 0;
	}

	GFramebuffers[0] = MEM_K0_TO_K1( Framebuffer0 );
	GFramebuffers[1] = MEM_K0_TO_K1( Framebuffer1 );
	VIDEO_ClearFrameBuffer( &GVideoMode, GFramebuffers[0], COLOR_BLACK );
	VIDEO_ClearFrameBuffer( &GVideoMode, GFramebuffers[1], COLOR_BLACK );
	console_init( GFramebuffers[0], 20, 20, GVideoMode.fbWidth, GVideoMode.xfbHeight,
		GVideoMode.fbWidth * VI_DISPLAY_PIX_SZ );
	VIDEO_Configure( &GVideoMode );
	VIDEO_SetNextFramebuffer( GFramebuffers[0] );
	VIDEO_SetBlack( FALSE );
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if( GVideoMode.viTVMode & VI_NON_INTERLACE )
		VIDEO_WaitVSync();

	GBackFramebuffer = 1;
	GPresentedFrames = 0;
	GXfbFrames[0] = GXfbFrames[1] = 0;
	GVideoInitialized = 1;
	UpdateSafeAreaRect();
	return 1;
}

int WiiVideoStart(void)
{
	if( !GVideoInitialized )
		return 0;
	if( GGXStarted )
		return 1;

	SYS_STDIO_Report( true );
	VIDEO_ClearFrameBuffer( &GVideoMode, GFramebuffers[0], COLOR_BLACK );
	VIDEO_ClearFrameBuffer( &GVideoMode, GFramebuffers[1], COLOR_BLACK );
	GVideoFifo = memalign( 32, WII_VIDEO_FIFO_BYTES );
	if( !GVideoFifo )
		return 0;
	memset( GVideoFifo, 0, WII_VIDEO_FIFO_BYTES );
	GX_Init( GVideoFifo, WII_VIDEO_FIFO_BYTES );

	GX_SetCopyClear( (GXColor){ 0, 0, 0, 255 }, GX_MAX_Z24 );
	GX_SetViewport( (f32)GSafeX, (f32)GSafeY, (f32)GSafeWidth, (f32)GSafeHeight, 0.0f, 1.0f );
	GX_SetScissor( GSafeX, GSafeY, GSafeWidth, GSafeHeight );
	GX_SetDispCopySrc( 0, 0, GVideoMode.fbWidth, GVideoMode.efbHeight );
	u32 CopyHeight = GX_SetDispCopyYScale( GX_GetYScaleFactor( GVideoMode.efbHeight, GVideoMode.xfbHeight ) );
	GX_SetDispCopyDst( GVideoMode.fbWidth, CopyHeight );
	GX_SetCopyFilter( GVideoMode.aa, GVideoMode.sample_pattern, GX_TRUE, GVideoMode.vfilter );
	GX_SetFieldMode( GVideoMode.field_rendering,
		GVideoMode.viHeight == 2 * GVideoMode.xfbHeight ? GX_ENABLE : GX_DISABLE );
	GX_SetPixelFmt( GX_PF_RGB8_Z24, GX_ZC_LINEAR );
	GX_SetCullMode( GX_CULL_NONE );
	GX_SetDispCopyGamma( GX_GM_1_0 );
	GX_SetColorUpdate( GX_TRUE );
	GX_SetZMode( GX_TRUE, GX_ALWAYS, GX_TRUE );
	GX_CopyDisp( GFramebuffers[GBackFramebuffer], GX_TRUE );
	GX_DrawDone();
	VIDEO_SetPostRetraceCallback( WiiVideoRetrace );
	GFlipRetrace = GRetraceCount;
	GFlipPending = 0;
	GGXStarted = 1;
	return 1;
}

void WiiVideoShutdown(void)
{
	VIDEO_SetBlack( TRUE );
	VIDEO_Flush();
	if( GGXStarted )
	{
		GX_AbortFrame();
		GGXStarted = 0;
	}
}

static u8 FloatToByte( float Value )
{
	if( Value <= 0.0f )
		return 0;
	if( Value >= 1.0f )
		return 255;
	return (u8)(Value * 255.0f + 0.5f);
}

void WiiVideoBeginFrame( float Red, float Green, float Blue )
{
	if( !GGXStarted )
		return;
	GXColor Clear = { FloatToByte(Red), FloatToByte(Green), FloatToByte(Blue), 255 };
	if( GSafeArea )
		Clear = (GXColor){ 0, 0, 0, 255 };
	GX_SetCopyClear( Clear, GX_MAX_Z24 );
	GX_SetColorUpdate( GX_TRUE );
	GX_SetZMode( GX_TRUE, GX_ALWAYS, GX_TRUE );
	GX_SetViewport( (f32)GSafeX, (f32)GSafeY, (f32)GSafeWidth, (f32)GSafeHeight, 0.0f, 1.0f );
	GX_SetScissor( GSafeX, GSafeY, GSafeWidth, GSafeHeight );
}

void WiiVideoPresent( int VSync )
{
	if( !GGXStarted )
		return;
#ifdef WII_PROFILE
	u32 Retrace = GRetraceCount;
	if( GProfileHaveRetrace )
	{
		u32 RetraceDelta = Retrace - GProfileLastRetrace;
		if( RetraceDelta>1 )
			G_WiiProfile.MissedVSyncs += RetraceDelta - 1;
	}
	GProfileLastRetrace = Retrace;
	GProfileHaveRetrace = 1;
	++G_WiiProfile.Presents;
#endif
	// The pending XFB must latch before GX reuses its back buffer.
	if( VSync && GFlipPending )
	{
#ifdef WII_PROFILE
		WII_PROFILE_TIMER_START(ProfileVSyncWaitStart);
#endif
		while( GRetraceCount==GFlipRetrace )
			VIDEO_WaitVSync();
#ifdef WII_PROFILE
		WII_PROFILE_VSYNC_WAIT_END(ProfileVSyncWaitStart);
#endif
	}
	GX_SetColorUpdate( GX_TRUE );
	GX_SetZMode( GX_TRUE, GX_ALWAYS, GX_TRUE );
	GX_CopyDisp( GFramebuffers[GBackFramebuffer], GX_TRUE );
#ifdef WII_PROFILE
	WII_PROFILE_TIMER_START(ProfileGPUWaitStart);
#endif
	GX_DrawDone();
#ifdef WII_PROFILE
	WII_PROFILE_GPU_WAIT_END(ProfileGPUWaitStart);
#endif
	VIDEO_SetNextFramebuffer( GFramebuffers[GBackFramebuffer] );
	VIDEO_Flush();
	GFlipRetrace = GRetraceCount;
	GFlipPending = 1;
	++GPresentedFrames;
	++GXfbFrames[GBackFramebuffer];
	GBackFramebuffer ^= 1;
}

const void* WiiVideoGetFrontFramebuffer(void)
{
	return GVideoInitialized ? GFramebuffers[GBackFramebuffer ^ 1] : NULL;
}

void WiiVideoSetCopyFilter( int Enable )
{
	if( !GGXStarted )
		return;
	GX_SetCopyFilter( GVideoMode.aa, GVideoMode.sample_pattern, Enable ? GX_TRUE : GX_FALSE,
		Enable ? GVideoMode.vfilter : NULL );
}

void WiiVideoSetSafeArea( int Percent )
{
	GSafeArea = ClampSafeArea( Percent );
	UpdateSafeAreaRect();
}

int WiiVideoGetLogicalWidth(void) { return GLogicalWidth; }
int WiiVideoGetLogicalHeight(void) { return GLogicalHeight; }
int WiiVideoIsWidescreen(void) { return GWidescreen; }
int WiiVideoGetEfbWidth(void) { return GVideoInitialized ? GVideoMode.fbWidth : 640; }
int WiiVideoGetEfbHeight(void) { return GVideoInitialized ? GVideoMode.efbHeight : 480; }
int WiiVideoGetXfbWidth(void) { return GVideoInitialized ? GVideoMode.fbWidth : 640; }
int WiiVideoGetXfbHeight(void) { return GVideoInitialized ? GVideoMode.xfbHeight : 480; }
unsigned int WiiVideoGetXfbSizeBytes(void)
{
	return GVideoInitialized ? VIDEO_GetFrameBufferSize( &GVideoMode ) : 0;
}
int WiiVideoGetRefreshRate(void)
{
	return GVideoInitialized && (GVideoMode.viTVMode >> 2) == VI_PAL ? 50 : 60;
}

const char* WiiVideoGetModeName(void)
{
	if( !GVideoInitialized )
		return "Unknown";
	int Format = GVideoMode.viTVMode >> 2;
	int Scan = GVideoMode.viTVMode & 3;
	int Progressive = Scan == VI_PROGRESSIVE;
	switch( Format )
	{
		case VI_NTSC: return Progressive ? "NTSC 480p" : "NTSC 480i";
		case VI_PAL: return Progressive ? "PAL 576p" : "PAL 576i";
		case VI_EURGB60: return Progressive ? "EuRGB60 480p" : "EuRGB60 480i";
		case VI_MPAL: return Progressive ? "MPAL 480p" : "MPAL 480i";
		default: return "Unknown";
	}
}

const char* WiiVideoGetStatusLine( int VSync, int SafeArea )
{
	int Percent = ClampSafeArea( SafeArea );
	snprintf( GStatusLine, sizeof(GStatusLine),
		"WiiVideo: mode %s, EFB %dx%d, XFB %dx%d, aspect %s, viewport %dx%d, vsync %s, safe area %d%%",
		WiiVideoGetModeName(), WiiVideoGetEfbWidth(), WiiVideoGetEfbHeight(),
		WiiVideoGetXfbWidth(), WiiVideoGetXfbHeight(), GWidescreen ? "16:9" : "4:3",
		GLogicalWidth, GLogicalHeight, VSync ? "on" : "off", Percent );
	return GStatusLine;
}

void WiiVideoGetSafeAreaRect( int* X, int* Y, int* Width, int* Height )
{
	if( X ) *X = GSafeX;
	if( Y ) *Y = GSafeY;
	if( Width ) *Width = GSafeWidth;
	if( Height ) *Height = GSafeHeight;
}

int WiiVideoGetPresentedFrames(void) { return GPresentedFrames; }
int WiiVideoGetXfbFrameCount( int Index )
{
	return Index >= 0 && Index < 2 ? GXfbFrames[Index] : 0;
}
