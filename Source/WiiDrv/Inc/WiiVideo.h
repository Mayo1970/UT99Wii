#ifndef _INC_WIIVIDEO
#define _INC_WIIVIDEO

int WiiVideoInit(void);
int WiiVideoStart(void);
void WiiVideoShutdown(void);
void WiiVideoBeginFrame(float Red, float Green, float Blue);
void WiiVideoPresent(int VSync);
const void* WiiVideoGetFrontFramebuffer(void);
void WiiVideoSetCopyFilter(int Enable);
void WiiVideoSetSafeArea(int Percent);

int WiiVideoGetLogicalWidth(void);
int WiiVideoGetLogicalHeight(void);
int WiiVideoIsWidescreen(void);
const char* WiiVideoGetModeName(void);
const char* WiiVideoGetStatusLine(int VSync, int SafeArea);
int WiiVideoGetEfbWidth(void);
int WiiVideoGetEfbHeight(void);
int WiiVideoGetXfbWidth(void);
int WiiVideoGetXfbHeight(void);
unsigned int WiiVideoGetXfbSizeBytes(void);
int WiiVideoGetRefreshRate(void);
void WiiVideoGetSafeAreaRect(int* X, int* Y, int* Width, int* Height);
int WiiVideoGetPresentedFrames(void);
int WiiVideoGetXfbFrameCount(int Index);

#endif
