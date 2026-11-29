#include "Core.h"

#include <gccore.h>
#include <ogc/console.h>
#include <ogc/pad.h>
#include <wiiuse/wpad.h>
#include <stdlib.h>
#include <stdio.h>

extern "C" { TCHAR GPackageUT99Wii[64] = TEXT("UT99Wii"); }

int main()
{
	VIDEO_Init();
	GXRModeObj* rmode = VIDEO_GetPreferredMode(NULL);
	void* xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	if (!xfb)
		return 1;

	console_init(xfb, 20, 20, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * VI_DISPLAY_PIX_SZ);
	VIDEO_Configure(rmode);
	VIDEO_SetNextFramebuffer(xfb);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (rmode->viTVMode & VI_NON_INTERLACE)
		VIDEO_WaitVSync();

	WPAD_Init();
	PAD_Init();

	printf("UT99Wii\nEngine version: %d\nPress HOME to exit\n", ENGINE_VERSION);

	for (;;)
	{
		WPAD_ScanPads();
		PAD_ScanPads();
		if ((WPAD_ButtonsDown(WPAD_CHAN_0) & WPAD_BUTTON_HOME) ||
			(PAD_ButtonsDown(0) & PAD_BUTTON_START))
			exit(0);
		VIDEO_WaitVSync();
	}
}
