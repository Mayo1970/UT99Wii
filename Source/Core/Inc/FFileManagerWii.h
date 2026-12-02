/*=============================================================================
	FFileManagerWii.h: Wii file manager layered over the Linux implementation.
=============================================================================*/

#ifndef _INC_FFILEMANAGERWII
#define _INC_FFILEMANAGERWII

#include "FFileManagerLinux.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

class FFileManagerWii : public FFileManagerLinux
{
private:
	static UBOOL WildcardMatch( const char* Pattern, const char* Name )
	{
		const char* Star = NULL;
		const char* Retry = NULL;
		while( *Name )
		{
			if( *Pattern=='*' )
			{
				Star = Pattern++;
				Retry = Name;
			}
			else if( tolower((unsigned char)*Pattern)==tolower((unsigned char)*Name) )
			{
				++Pattern;
				++Name;
			}
			else if( Star )
			{
				Pattern = Star + 1;
				Name = ++Retry;
			}
			else
				return 0;
		}
		while( *Pattern=='*' )
			++Pattern;
		return *Pattern==0;
	}

public:
	UBOOL Move( const TCHAR* Dest, const TCHAR* Src, UBOOL ReplaceExisting=1, UBOOL EvenIfReadOnly=0, UBOOL Attributes=0 )
	{
		guard(FFileManagerWii::Move);
		(void)Attributes;
		// appToAnsi may share one static buffer, so copy both paths.
		char AnsiDest[1024];
		char AnsiSrc[1024];
		if( appStrlen(Dest)>=sizeof(AnsiDest) || appStrlen(Src)>=sizeof(AnsiSrc) )
			return 0;
		strcpy( AnsiDest, appToAnsi(Dest) );
		strcpy( AnsiSrc, appToAnsi(Src) );
		struct stat SourceInfo;
		if( stat(AnsiSrc,&SourceInfo)!=0 )
			return 0;
		if( EvenIfReadOnly )
			chmod( AnsiSrc, S_IRUSR | S_IWUSR );
		if( ReplaceExisting )
		{
			if( EvenIfReadOnly )
				chmod( AnsiDest, S_IRUSR | S_IWUSR );
			if( unlink(AnsiDest)!=0 && errno!=ENOENT )
				return 0;
		}
		else
		{
			struct stat DestInfo;
			if( stat(AnsiDest,&DestInfo)==0 )
				return 0;
		}
		// FAT rename cannot replace an existing destination.
		return rename( AnsiSrc, AnsiDest )==0;
		unguard;
	}

	TArray<FString> FindFiles( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
	{
		guard(FFileManagerWii::FindFiles);
		TArray<FString> Result;
		if( (!Files && !Directories) || !Filename )
			return Result;

		char Spec[1024];
		if( appStrlen(Filename) >= sizeof(Spec) )
			return Result;
		const char* AnsiSpec = appToAnsi(Filename);
		size_t SpecLength = strlen( AnsiSpec );
		if( SpecLength >= sizeof(Spec) )
			return Result;
		memcpy( Spec, AnsiSpec, SpecLength + 1 );
		for( char* Cur=Spec; *Cur; ++Cur )
			if( *Cur=='\\' )
				*Cur='/';

		char* FileStart = strrchr( Spec, '/' );
		char Path[1024];
		char Pattern[256];
		if( FileStart )
		{
			size_t PathLength = (size_t)(FileStart - Spec) + 1;
			size_t PatternLength = strlen( FileStart + 1 );
			if( PathLength >= sizeof(Path) || PatternLength >= sizeof(Pattern) )
				return Result;
			memcpy( Path, Spec, PathLength );
			Path[PathLength] = 0;
			memcpy( Pattern, FileStart + 1, PatternLength + 1 );
		}
		else
		{
			appStrcpy( Path, "./" );
			if( strlen(Spec) >= sizeof(Pattern) )
				return Result;
			strcpy( Pattern, Spec );
		}

		DIR* Directory = opendir( Path );
		if( !Directory )
			return Result;

		struct dirent* Entry;
		while( (Entry=readdir(Directory)) != NULL )
		{
			if( !strcmp( Entry->d_name, "." ) || !strcmp( Entry->d_name, ".." ) )
				continue;
			if( !WildcardMatch( Pattern, Entry->d_name ) )
				continue;

			// A stat per entry rescans the FAT directory, so it is only the fallback.
			UBOOL IsDirectory = Entry->d_type==DT_DIR;
			if( Entry->d_type==DT_UNKNOWN )
			{
				char FullPath[1300];
				struct stat Info;
				int Written = snprintf( FullPath, sizeof(FullPath), "%s%s", Path, Entry->d_name );
				if( Written<0 || (size_t)Written>=sizeof(FullPath) || stat(FullPath,&Info)!=0 )
					continue;
				IsDirectory = S_ISDIR(Info.st_mode);
			}
			if( (IsDirectory && Directories) || (!IsDirectory && Files) )
				new(Result)FString(Entry->d_name);
		}
		closedir( Directory );
		return Result;
		unguard;
	}
};

#endif
