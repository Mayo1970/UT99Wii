#include "Core.h"
#include "FConfigCacheIni.h"
#include "WiiDrv.h"

#include <stdio.h>
#include <string.h>

static UBOOL ReadInt( const TCHAR* Section, const TCHAR* Key, INT Expected, const TCHAR* Filename )
{
	INT Value = 0;
	return GConfig->GetInt(Section,Key,Value,Filename) && Value==Expected;
}

static UBOOL ReadString( const TCHAR* Section, const TCHAR* Key, const TCHAR* Expected, const TCHAR* Filename )
{
	TCHAR Value[256];
	return GConfig->GetString(Section,Key,Value,ARRAY_COUNT(Value),Filename)
		&& appStricmp(Value,Expected)==0;
}

UBOOL WiiSettingsTestRun()
{
	const char* Root = WiiDrvDataRoot();
	char StagePath[1024];
	if( !Root )
		return 0;
	int Written = snprintf( StagePath, sizeof(StagePath), "%ssettings-stage.txt", Root );
	if( Written<0 || (size_t)Written>=sizeof(StagePath) )
		return 0;
	FILE* File = fopen( StagePath, "rb" );
	if( !File )
		return 0;
	char Stage[16] = "";
	UBOOL ReadOk = fgets(Stage,sizeof(Stage),File)!=NULL;
	UBOOL CloseOk = fclose(File)==0;
	if( !ReadOk || !CloseOk )
		return 0;
	Stage[strcspn(Stage,"\r\n")] = 0;
	if( !strcmp(Stage,"a") )
	{
		if( !ReadInt(TEXT("WiiDrv.WiiClient"),TEXT("SafeArea"),7,TEXT("UnrealTournament.ini"))
		|| !ReadInt(TEXT("UT99Wii"),TEXT("IniVersion"),5,TEXT("UnrealTournament.ini"))
		|| !ReadInt(TEXT("UT99Wii"),TEXT("IniVersion"),1,TEXT("User.ini")) )
			return 0;
		GConfig->SetInt(TEXT("WiiDrv.WiiClient"),TEXT("SafeArea"),17,TEXT("UnrealTournament.ini"));
		GConfig->SetString(TEXT("Engine.Input"),TEXT("F12"),TEXT("Button bFire | Fire"),TEXT("User.ini"));
		printf( "UTW_SETTINGS phase_a defaults and writes staged\n" );
		return 1;
	}
	if( !strcmp(Stage,"b") )
	{
		if( !ReadInt(TEXT("WiiDrv.WiiClient"),TEXT("SafeArea"),17,TEXT("UnrealTournament.ini"))
		|| !ReadString(TEXT("Engine.Input"),TEXT("F12"),TEXT("Button bFire | Fire"),TEXT("User.ini")) )
			return 0;
		printf( "UTW_SETTINGS phase_b persisted values read\n" );
		return 1;
	}
	if( !strcmp(Stage,"c") )
	{
		if( !ReadString(TEXT("Engine.Engine"),TEXT("ViewportManager"),TEXT("WiiDrv.WiiClient"),TEXT("UnrealTournament.ini")) )
			return 0;
		printf( "UTW_SETTINGS phase_c Wii defaults restored\n" );
		return 1;
	}
	if( !strcmp(Stage,"d") )
	{
		if( !ReadString(TEXT("Engine.Engine"),TEXT("DefaultServerGame"),TEXT("Botpack.DeathMatchPlus"),TEXT("UnrealTournament.ini"))
		|| !ReadInt(TEXT("UT99Wii"),TEXT("IniVersion"),5,TEXT("UnrealTournament.ini"))
		|| !ReadString(TEXT("UBrowser.UBrowserUpdateServerLink"),TEXT("UpdateServerAddress"),TEXT("0.0.0.0"),TEXT("UnrealTournament.ini"))
		|| !ReadString(TEXT("UTBrowser.UTBrowserUpdateServerLink"),TEXT("UpdateServerAddress"),TEXT("0.0.0.0"),TEXT("UnrealTournament.ini"))
		|| !ReadString(TEXT("Engine.Input"),TEXT("F12"),TEXT("Button bFire | Fire"),TEXT("User.ini")) )
			return 0;
		printf( "UTW_SETTINGS phase_d defaults merged and binding kept\n" );
		return 1;
	}
	if( !strcmp(Stage,"e") )
	{
		GConfig->SetInt(TEXT("WiiDrv.WiiClient"),TEXT("SafeArea"),29,TEXT("UnrealTournament.ini"));
		printf( "UTW_SETTINGS phase_e failed-write staged\n" );
		return 1;
	}
	return 0;
}
