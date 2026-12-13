#ifndef _INC_WIIAUDIO
#define _INC_WIIAUDIO

#include "WiiDrv.h"

#define WII_AUDIO_VOICES 32

struct FWiiAudioSample
{
	const void* Data;
	DWORD Frames;
	DWORD SampleRate;
	DWORD LoopStart;
	DWORD LoopEnd;
	BYTE Channels;
	BYTE BitsPerSample;
	BYTE Loop;
	BYTE Reserved;
	void* Owner;
	FWiiAudioSample* Next;
};

struct FWiiAudioStats
{
	DWORD ClippedFrames;
	DWORD BlocksMixed;
	DWORD Underruns;
	DWORD MaxMixMicroseconds;
	DWORD PeakLeft;
	DWORD PeakRight;
	QWORD SumSquaresLeft;
	QWORD SumSquaresRight;
	DWORD MusicMaxRenderMicroseconds;
	QWORD MusicTotalRenderMicroseconds;
	DWORD MusicPeak;
	DWORD MusicClippedSamples;
	QWORD MusicSumSquares;
	QWORD MusicRawSumSquares;
	INT MusicOrder;
};

typedef DWORD FWiiAudioHandle;

WIIDRV_API UBOOL WiiAudioMixerInit();
WIIDRV_API void WiiAudioMixerShutdown();
WIIDRV_API void WiiAudioStopDMA();
WIIDRV_API FWiiAudioHandle WiiAudioStart( const FWiiAudioSample* Sample, DWORD Step, INT GainLeft, INT GainRight );
WIIDRV_API void WiiAudioUpdate( FWiiAudioHandle Handle, DWORD Step, INT GainLeft, INT GainRight );
WIIDRV_API void WiiAudioStop( FWiiAudioHandle Handle );
WIIDRV_API UBOOL WiiAudioFinished( FWiiAudioHandle Handle );
WIIDRV_API void WiiAudioStopSample( const FWiiAudioSample* Sample );
WIIDRV_API void WiiAudioStopAll();
WIIDRV_API void* WiiAudioMusicLoad( const void* Data, INT Size );
WIIDRV_API void* WiiAudioMusicLoadStream( FArchive& Ar, INT Size );
WIIDRV_API UBOOL WiiAudioMusicGetInfo( void* Context, INT& Channels, INT& Orders, INT& HigherOrder, INT& LastOrder );
WIIDRV_API UBOOL WiiAudioMusicPlay( void* Context, INT Order );
WIIDRV_API void WiiAudioMusicStop( void* Context );
WIIDRV_API void WiiAudioMusicSetGain( INT Gain );
WIIDRV_API void WiiAudioMusicUnload( void* Context );

#ifdef UT99WII_AUDIO_TEST
WIIDRV_API void WiiAudioResetStats();
WIIDRV_API void WiiAudioGetStats( FWiiAudioStats& Stats );
#endif

class WIIDRV_API UWiiAudioSubsystem : public UAudioSubsystem
{
	DECLARE_CLASS( UWiiAudioSubsystem, UAudioSubsystem, CLASS_Config )

public:
	BITFIELD ReverseStereo;
	BITFIELD UseSurround;
	BITFIELD Use3dHardware;
	BITFIELD LowSoundQuality;
	INT Channels;
	BYTE SoundVolume;
	BYTE MusicVolume;
	UMusic* CurrentMusic;
	BYTE CurrentSection;
	FLOAT MusicFade;
	DOUBLE LastTime;
	FLOAT AmbientFactor;
	FLOAT DopplerSpeed;

	struct FPlayingSound
	{
		FWiiAudioHandle Handle;
		AActor* Actor;
		INT Id;
		USound* Sound;
		FVector Location;
		FLOAT Volume;
		FLOAT Radius;
		FLOAT Pitch;
		FLOAT Priority;
		UBOOL Active;
		FPlayingSound();
		FPlayingSound( AActor* InActor, INT InId, USound* InSound, FVector InLocation, FLOAT InVolume, FLOAT InRadius, FLOAT InPitch, FLOAT InPriority );
	};

	UWiiAudioSubsystem();
	void StaticConstructor();
	virtual void Destroy();
	virtual void PostEditChange();
	virtual void ShutdownAfterError();
	virtual UBOOL Init();
	virtual void SetViewport( UViewport* InViewport );
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	virtual void Update( FPointRegion Region, FCoords& Coords );
	virtual void RegisterMusic( UMusic* Music );
	virtual void UnregisterMusic( UMusic* Music );
	virtual void RegisterSound( USound* Sound );
	virtual void UnregisterSound( USound* Sound );
	virtual UBOOL PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch );
	virtual void NoteDestroy( AActor* Actor );
	virtual UBOOL GetLowQualitySetting();
	virtual UViewport* GetViewport();
	virtual void RenderAudioGeometry( FSceneNode* Frame );
	virtual void PostRender( FSceneNode* Frame );

private:
	UViewport* Viewport;
	FPlayingSound PlayingSounds[WII_AUDIO_VOICES];
	INT FreeSlot;
	UBOOL Initialized;
	void ClampConfig();
	void LoadMusic( UMusic* Music );
	void StopSound( INT Index );
	FLOAT SoundPriority( FVector Location, FLOAT Volume, FLOAT Radius ) const;
};

#endif
