#include "WiiDrv.h"
#include "WiiIniDefaults.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const size_t WII_INI_CAPACITY = 64 * 1024;
static const char WII_INI_COMPLETE_MARKER[] = ";UT99WII_COMPLETE\r\n";

struct FWiiForcedIniKey
{
	INT Version;
	const char* Section;
	const char* Key;
};

// Version 2: SafeArea 0 cut the HUD on real TVs, and no menu could change it.
// Version 3: the MOTD resolved a dead host on every query and stalled the browser.
// Version 4: SafeArea 5 still cut the menu bar and edges on a CRT.
// Version 5: SafeArea 10 left a wide black border on a CRT.
static const FWiiForcedIniKey GForcedIniKeys[] = {
	{ 2, "WiiDrv.WiiClient", "SafeArea" },
	{ 3, "UBrowser.UBrowserUpdateServerLink", "UpdateServerAddress" },
	{ 3, "UTBrowser.UTBrowserUpdateServerLink", "UpdateServerAddress" },
	{ 4, "WiiDrv.WiiClient", "SafeArea" },
	{ 5, "WiiDrv.WiiClient", "SafeArea" } };
static const size_t GForcedIniKeyCount = ARRAY_COUNT(GForcedIniKeys);

static UBOOL FileExists( const char* Filename )
{
	struct stat Info;
	return stat(Filename,&Info)==0;
}

static UBOOL ReadFile( const char* Filename, char* Text, size_t Capacity, size_t* Length )
{
	FILE* File = fopen( Filename, "rb" );
	if( !File )
		return 0;
	if( fseek(File,0,SEEK_END)!=0 )
	{
		fclose( File );
		return 0;
	}
	long FileLength = ftell( File );
	if( FileLength<0 || (size_t)FileLength>=Capacity || fseek(File,0,SEEK_SET)!=0 )
	{
		fclose( File );
		return 0;
	}
	size_t ReadLength = fread( Text, 1, (size_t)FileLength, File );
	UBOOL ReadOk = ReadLength==(size_t)FileLength;
	UBOOL CloseOk = fclose(File)==0;
	UBOOL Ok = ReadOk && CloseOk;
	if( !Ok )
		return 0;
	Text[ReadLength] = 0;
	*Length = ReadLength;
	return 1;
}

static UBOOL WriteTemp( const char* Filename, const void* Data, size_t Length )
{
	FILE* File = fopen( Filename, "wb" );
	if( !File )
		return 0;
	UBOOL Ok = fwrite(Data,1,Length,File)==Length && fflush(File)==0;
	if( fclose(File)!=0 )
		Ok = 0;
	return Ok;
}

static UBOOL WriteSafe( const char* Filename, const void* Data, size_t Length )
{
	char Temp[1024];
	char Backup[1024];
	int Written = snprintf( Temp, sizeof(Temp), "%s.tmp", Filename );
	if( Written<0 || (size_t)Written>=sizeof(Temp) )
	{
		printf( "UTW_INI write failed %s step=path\n", Filename );
		return 0;
	}
	Written = snprintf( Backup, sizeof(Backup), "%s.bak", Filename );
	if( Written<0 || (size_t)Written>=sizeof(Backup) )
	{
		printf( "UTW_INI write failed %s step=path\n", Filename );
		return 0;
	}
	if( !WriteTemp(Temp,Data,Length) )
	{
		printf( "UTW_INI write failed %s step=temp-write\n", Filename );
		return 0;
	}
	if( FileExists(Filename) )
	{
		chmod( Backup, S_IRUSR | S_IWUSR );
		if( unlink(Backup)!=0 && errno!=ENOENT )
		{
			printf( "UTW_INI write failed %s step=old-backup-delete\n", Filename );
			return 0;
		}
		chmod( Filename, S_IRUSR | S_IWUSR );
		if( rename(Filename,Backup)!=0 )
		{
			printf( "UTW_INI write failed %s step=target-to-backup\n", Filename );
			return 0;
		}
	}
	if( rename(Temp,Filename)!=0 )
	{
		if( !FileExists(Filename) && FileExists(Backup) )
			rename( Backup, Filename );
		printf( "UTW_INI write failed %s step=temp-to-target\n", Filename );
		return 0;
	}
	return 1;
}

static UBOOL IsCompleteTemp( const char* Filename )
{
	char Tail[sizeof(WII_INI_COMPLETE_MARKER)-1];
	// The final sentinel distinguishes a full write from a partial file ending at an earlier line break.
	FILE* File = fopen( Filename, "rb" );
	if( !File || fseek(File,0,SEEK_END)!=0 )
	{
		if( File ) fclose( File );
		return 0;
	}
	long Length = ftell( File );
	UBOOL ReadOk = Length>=(long)(sizeof(WII_INI_COMPLETE_MARKER)-1)
		&& Length<(long)(WII_INI_CAPACITY+sizeof(WII_INI_COMPLETE_MARKER)-1)
		&& fseek(File,-(long)(sizeof(WII_INI_COMPLETE_MARKER)-1),SEEK_END)==0
		&& fread(Tail,1,sizeof(Tail),File)==sizeof(Tail);
	UBOOL CloseOk = fclose(File)==0;
	return ReadOk && CloseOk && memcmp(Tail,WII_INI_COMPLETE_MARKER,sizeof(Tail))==0;
}

static UBOOL RecoverFile( const char* Filename )
{
	if( FileExists(Filename) )
		return 1;
	char Temp[1024];
	char Backup[1024];
	int Written = snprintf( Temp, sizeof(Temp), "%s.tmp", Filename );
	if( Written<0 || (size_t)Written>=sizeof(Temp) )
		return 0;
	Written = snprintf( Backup, sizeof(Backup), "%s.bak", Filename );
	if( Written<0 || (size_t)Written>=sizeof(Backup) )
		return 0;
	if( IsCompleteTemp(Temp) && rename(Temp,Filename)==0 )
		return 1;
	if( FileExists(Backup) && rename(Backup,Filename)==0 )
		return 1;
	return 0;
}

static UBOOL NextLine( const char* Text, size_t Length, size_t* Cursor, size_t* Start, size_t* ContentEnd, size_t* End )
{
	if( *Cursor>=Length )
		return 0;
	*Start = *Cursor;
	while( *Cursor<Length && Text[*Cursor]!='\r' && Text[*Cursor]!='\n' )
		++*Cursor;
	*ContentEnd = *Cursor;
	if( *Cursor<Length && Text[*Cursor]=='\r' )
		++*Cursor;
	if( *Cursor<Length && Text[*Cursor]=='\n' )
		++*Cursor;
	*End = *Cursor;
	return 1;
}

static void TrimRange( const char* Text, size_t* Start, size_t* End )
{
	while( *Start<*End && isspace((unsigned char)Text[*Start]) )
		++*Start;
	while( *End>*Start && isspace((unsigned char)Text[*End-1]) )
		--*End;
}

static UBOOL RangeEquals( const char* Text, size_t Start, size_t End, const char* Value )
{
	while( Start<End && isspace((unsigned char)Text[Start]) )
		++Start;
	while( End>Start && isspace((unsigned char)Text[End-1]) )
		--End;
	return strlen(Value)==End-Start && strncasecmp(Text+Start,Value,End-Start)==0;
}

static UBOOL ParseSectionLine( const char* Text, size_t Start, size_t End, char* Section, size_t SectionCapacity )
{
	TrimRange( Text, &Start, &End );
	if( End-Start<2 || Text[Start]!='[' || Text[End-1]!=']' )
		return 0;
	++Start;
	--End;
	size_t Length = End-Start;
	if( Length>=SectionCapacity )
		return 0;
	memcpy( Section, Text+Start, Length );
	Section[Length] = 0;
	return 1;
}

static UBOOL ParseKeyLine( const char* Text, size_t Start, size_t End, size_t* KeyStart, size_t* KeyEnd, size_t* ValueStart, size_t* ValueEnd )
{
	size_t Equal = Start;
	while( Equal<End && Text[Equal]!='=' )
		++Equal;
	if( Equal==End )
		return 0;
	*KeyStart = Start;
	*KeyEnd = Equal;
	TrimRange( Text, KeyStart, KeyEnd );
	*ValueStart = Equal+1;
	*ValueEnd = End;
	TrimRange( Text, ValueStart, ValueEnd );
	return *KeyEnd>*KeyStart;
}

static UBOOL FindKey( const char* Text, size_t Length, const char* WantedSection, const char* WantedKey,
	UBOOL* SectionFound, size_t* SectionEnd, size_t* FoundLineStart, size_t* FoundLineEnd,
	size_t* FoundKeyStart, size_t* FoundKeyEnd, size_t* FoundValueStart, size_t* FoundValueEnd )
{
	size_t Cursor = 0;
	size_t Start, ContentEnd, End;
	UBOOL InSection = 0;
	*SectionFound = 0;
	*SectionEnd = Length;
	UBOOL Found = 0;
	while( NextLine(Text,Length,&Cursor,&Start,&ContentEnd,&End) )
	{
		char Section[256];
		if( ParseSectionLine(Text,Start,ContentEnd,Section,sizeof(Section)) )
		{
			if( InSection )
				*SectionEnd = Start;
			InSection = strcasecmp(Section,WantedSection)==0;
			if( InSection )
				*SectionFound = 1;
			continue;
		}
		if( !InSection )
			continue;
		size_t KeyStart, KeyEnd, ValueStart, ValueEnd;
		if( ParseKeyLine(Text,Start,ContentEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd)
		&& RangeEquals(Text,KeyStart,KeyEnd,WantedKey) )
		{
			Found = 1;
			if( FoundLineStart ) *FoundLineStart = Start;
			if( FoundLineEnd ) *FoundLineEnd = End;
			if( FoundKeyStart ) *FoundKeyStart = KeyStart;
			if( FoundKeyEnd ) *FoundKeyEnd = KeyEnd;
			if( FoundValueStart ) *FoundValueStart = ValueStart;
			if( FoundValueEnd ) *FoundValueEnd = ValueEnd;
		}
	}
	if( InSection )
		*SectionEnd = Length;
	return Found;
}

static UBOOL InsertText( char* Text, size_t* Length, size_t Position, const char* Insert, size_t InsertLength )
{
	UBOOL AddNewline = Position>0 && Text[Position-1]!='\n' && Text[Position-1]!='\r';
	size_t Extra = InsertLength + (AddNewline ? 2 : 0);
	if( *Length+Extra>=WII_INI_CAPACITY )
		return 0;
	memmove( Text+Position+Extra, Text+Position, *Length-Position+1 );
	if( AddNewline )
	{
		Text[Position++]='\r';
		Text[Position++]='\n';
	}
	memcpy( Text+Position, Insert, InsertLength );
	*Length += Extra;
	return 1;
}

static UBOOL ReplaceLineValue( char* Text, size_t* Length, size_t LineStart, size_t LineEnd,
	size_t KeyStart, size_t KeyEnd, const char* Value )
{
	char NewLine[1024];
	int Written = snprintf( NewLine, sizeof(NewLine), "%.*s=%s\r\n",
		(int)(KeyEnd-KeyStart), Text+KeyStart, Value );
	if( Written<0 || (size_t)Written>=sizeof(NewLine) )
		return 0;
	size_t OldLength = LineEnd-LineStart;
	size_t NewLength = (size_t)Written;
	if( *Length-OldLength+NewLength>=WII_INI_CAPACITY )
		return 0;
	memmove( Text+LineStart+NewLength, Text+LineEnd, *Length-LineEnd+1 );
	memcpy( Text+LineStart, NewLine, NewLength );
	*Length = *Length-OldLength+NewLength;
	return 1;
}

static UBOOL EnsureKey( char* Text, size_t* Length, const char* Section, const char* Key, const char* Value, UBOOL Force )
{
	UBOOL SectionFound;
	size_t SectionEnd, LineStart=0, LineEnd=0, KeyStart=0, KeyEnd=0, ValueStart, ValueEnd;
	UBOOL Found = FindKey(Text,*Length,Section,Key,&SectionFound,&SectionEnd,
		&LineStart,&LineEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd);
	if( Found )
	{
		if( !Force )
			return 1;
		return ReplaceLineValue(Text,Length,LineStart,LineEnd,KeyStart,KeyEnd,Value);
	}
	char Insert[1200];
	int Written;
	if( SectionFound )
		Written = snprintf( Insert, sizeof(Insert), "%s=%s\r\n", Key, Value );
	else
		Written = snprintf( Insert, sizeof(Insert), "[%s]\r\n%s=%s\r\n", Section, Key, Value );
	if( Written<0 || (size_t)Written>=sizeof(Insert) )
		return 0;
	return InsertText( Text, Length, SectionFound ? SectionEnd : *Length, Insert, (size_t)Written );
}

static INT ParseVersion( const char* Text, size_t Length, const char* Section )
{
	UBOOL SectionFound;
	size_t SectionEnd, LineStart, LineEnd, KeyStart, KeyEnd, ValueStart, ValueEnd;
	if( !FindKey(Text,Length,Section,"IniVersion",&SectionFound,&SectionEnd,
		&LineStart,&LineEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd) )
		return 0;
	char Value[32];
	size_t ValueLength = ValueEnd-ValueStart;
	if( ValueLength>=sizeof(Value) )
		return 0;
	memcpy( Value, Text+ValueStart, ValueLength );
	Value[ValueLength] = 0;
	return atoi(Value);
}

static UBOOL HasVersionKey( const char* Text, size_t Length, const char* Section )
{
	UBOOL SectionFound;
	size_t SectionEnd, LineStart, LineEnd, KeyStart, KeyEnd, ValueStart, ValueEnd;
	return FindKey(Text,Length,Section,"IniVersion",&SectionFound,&SectionEnd,
		&LineStart,&LineEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd);
}

static UBOOL HasWiiViewportManager( const char* Text, size_t Length )
{
	UBOOL SectionFound;
	size_t SectionEnd, LineStart, LineEnd, KeyStart, KeyEnd, ValueStart, ValueEnd;
	if( !FindKey(Text,Length,"Engine.Engine","ViewportManager",&SectionFound,&SectionEnd,
		&LineStart,&LineEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd) )
		return 0;
	return RangeEquals(Text,ValueStart,ValueEnd,"WiiDrv.WiiClient");
}

static UBOOL IsForcedKey( INT TargetVersion, INT OldVersion, const char* Section, const char* Key )
{
	for( size_t Index=0; Index<GForcedIniKeyCount; ++Index )
		if( GForcedIniKeys[Index].Version>OldVersion && GForcedIniKeys[Index].Version<=TargetVersion
		&& strcasecmp(GForcedIniKeys[Index].Section,Section)==0 && strcasecmp(GForcedIniKeys[Index].Key,Key)==0 )
			return 1;
	return 0;
}

static UBOOL MergeDefaults( char* Text, size_t* Length, const char* DefaultText, size_t DefaultsLength )
{
	INT OldVersion = ParseVersion(Text,*Length,"UT99Wii");
	INT TargetVersion = ParseVersion(DefaultText,DefaultsLength,"UT99Wii");
	if( OldVersion>=TargetVersion )
		return 1;
	char Section[256] = "";
	size_t Cursor = 0;
	size_t Start, ContentEnd, End;
	while( NextLine(DefaultText,DefaultsLength,&Cursor,&Start,&ContentEnd,&End) )
	{
		char NewSection[256];
		if( ParseSectionLine(DefaultText,Start,ContentEnd,NewSection,sizeof(NewSection)) )
		{
			strcpy( Section, NewSection );
			continue;
		}
		if( !Section[0] )
			continue;
		size_t KeyStart, KeyEnd, ValueStart, ValueEnd;
		if( !ParseKeyLine(DefaultText,Start,ContentEnd,&KeyStart,&KeyEnd,&ValueStart,&ValueEnd) )
			continue;
		char Key[256];
		char Value[768];
		size_t KeyLength = KeyEnd-KeyStart;
		size_t ValueLength = ValueEnd-ValueStart;
		if( KeyLength>=sizeof(Key) || ValueLength>=sizeof(Value) )
			return 0;
		memcpy(Key,DefaultText+KeyStart,KeyLength); Key[KeyLength]=0;
		memcpy(Value,DefaultText+ValueStart,ValueLength); Value[ValueLength]=0;
		UBOOL Force = IsForcedKey(TargetVersion,OldVersion,Section,Key);
		if( !EnsureKey(Text,Length,Section,Key,Value,Force) )
			return 0;
	}
	char Version[32];
	snprintf( Version, sizeof(Version), "%d", TargetVersion );
	return EnsureKey(Text,Length,"UT99Wii","IniVersion",Version,1);
}

static UBOOL AppendCompleteMarker( char* Text, size_t* Length )
{
	const size_t MarkerLength = sizeof(WII_INI_COMPLETE_MARKER)-1;
	for( size_t Position=0; Position+MarkerLength<=*Length; )
	{
		if( (Position==0 || Text[Position-1]=='\n')
		&& memcmp(Text+Position,WII_INI_COMPLETE_MARKER,MarkerLength)==0 )
		{
			memmove(Text+Position,Text+Position+MarkerLength,*Length-Position-MarkerLength+1);
			*Length -= MarkerLength;
		}
		else
			++Position;
	}
	if( *Length && Text[*Length-1]!='\n' && Text[*Length-1]!='\r' )
	{
		if( *Length+2+MarkerLength>=WII_INI_CAPACITY )
			return 0;
		Text[(*Length)++]='\r';
		Text[(*Length)++]='\n';
	}
	if( *Length+MarkerLength>=WII_INI_CAPACITY )
		return 0;
	memcpy(Text+*Length,WII_INI_COMPLETE_MARKER,MarkerLength);
	*Length += MarkerLength;
	Text[*Length]=0;
	return 1;
}

static UBOOL WriteTextSafely( const char* Filename, char* Text, size_t* Length )
{
	return AppendCompleteMarker(Text,Length) && WriteSafe(Filename,Text,*Length);
}

static UBOOL MoveToPCBackup( const char* Filename )
{
	char Backup[1024];
	int Written = snprintf( Backup, sizeof(Backup), "%s.pc.bak", Filename );
	if( Written<0 || (size_t)Written>=sizeof(Backup) )
		return 0;
	chmod( Backup, S_IRUSR | S_IWUSR );
	if( unlink(Backup)!=0 && errno!=ENOENT )
		return 0;
	chmod( Filename, S_IRUSR | S_IWUSR );
	return rename( Filename, Backup )==0;
}

// One heap buffer for both files: a PC ini is larger than a Wii one, and MEM1 stack space is tight.
static char* GIniText = NULL;

static UBOOL ReplaceWithEmbedded( const char* Filename, const char* Data, size_t Length )
{
	if( !MoveToPCBackup(Filename) )
	{
		printf( "UTW_INI write failed %s step=pc-backup\n", Filename );
		return 0;
	}
	return WriteSafe( Filename, Data, Length );
}

static UBOOL PrepareIni( const char* Filename, const char* Data, size_t DataLength, UBOOL IsSystem, UBOOL* PCOrMissing )
{
	size_t Length = 0;
	RecoverFile( Filename );
	if( !FileExists(Filename) )
	{
		*PCOrMissing = 1;
		return WriteSafe( Filename, Data, DataLength );
	}
	if( !ReadFile(Filename,GIniText,WII_INI_CAPACITY,&Length) )
	{
		// An unreadable or oversized file is kept as .pc.bak so the game still boots.
		printf( "UTW_INI read failed %s step=read\n", Filename );
		*PCOrMissing = 1;
		return ReplaceWithEmbedded( Filename, Data, DataLength );
	}
	*PCOrMissing = IsSystem ? !HasWiiViewportManager(GIniText,Length) : (*PCOrMissing && !HasVersionKey(GIniText,Length,"UT99Wii"));
	if( *PCOrMissing )
		return ReplaceWithEmbedded( Filename, Data, DataLength );
	if( ParseVersion(GIniText,Length,"UT99Wii")<ParseVersion(Data,DataLength,"UT99Wii") )
	{
		if( !MergeDefaults(GIniText,&Length,Data,DataLength) )
		{
			printf( "UTW_INI merge failed %s step=defaults\n", Filename );
			return 0;
		}
		return WriteTextSafely( Filename, GIniText, &Length );
	}
	return 1;
}

UBOOL WiiDrvPrepareInis()
{
	const char* Base = appBaseDir();
	char SystemIni[1024];
	char UserIni[1024];
	int Written = snprintf( SystemIni, sizeof(SystemIni), "%sUnrealTournament.ini", Base );
	if( Written<0 || (size_t)Written>=sizeof(SystemIni) )
		return 0;
	Written = snprintf( UserIni, sizeof(UserIni), "%sUser.ini", Base );
	if( Written<0 || (size_t)Written>=sizeof(UserIni) )
		return 0;
	GIniText = (char*)malloc( WII_INI_CAPACITY );
	if( !GIniText )
	{
		printf( "UTW_INI no memory for the ini buffer\n" );
		return 0;
	}
	UBOOL SystemPCOrMissing = 0;
	UBOOL SystemOk = PrepareIni( SystemIni, GEmbeddedUnrealTournamentIni, GEmbeddedUnrealTournamentIniLength, 1, &SystemPCOrMissing );
	// User.ini counts as PC only when it has no IniVersion and the system ini was PC or missing.
	UBOOL UserPC = SystemPCOrMissing;
	UBOOL UserOk = PrepareIni( UserIni, GEmbeddedUserIni, GEmbeddedUserIniLength, 0, &UserPC );
	free( GIniText );
	GIniText = NULL;
	return SystemOk && UserOk;
}
