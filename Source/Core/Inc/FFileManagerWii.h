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

// One sector-aligned 32 KB buffer; _IONBF keeps newlib from buffering a second time.
class FArchiveWiiReader : public FArchive
{
public:
	enum { BufferBytes=32*1024, MinFillBytes=4096, SectorBytes=512 };

	FArchiveWiiReader( FILE* InFile, FOutputDevice* InError, INT InSize )
	:	File		( InFile )
	,	Error		( InError )
	,	Size		( InSize )
	,	Pos			( 0 )
	,	BufferBase	( 0 )
	,	BufferCount	( 0 )
	,	FillBytes	( MinFillBytes )
	,	RawBuffer	( (BYTE*)appMalloc( BufferBytes+31, TEXT("WiiFileBuffer") ) )
	// The SD driver reads straight into 32-byte aligned buffers; others go through a bounce copy.
	,	Buffer		( (BYTE*)(((uintptr_t)RawBuffer+31) & ~(uintptr_t)31) )
	{
		guard(FArchiveWiiReader::FArchiveWiiReader);
		ArIsLoading = ArIsPersistent = 1;
		++OpenCount();
		if( OpenCount()>PeakCount() )
			PeakCount() = OpenCount();
		unguard;
	}
	~FArchiveWiiReader()
	{
		guard(FArchiveWiiReader::~FArchiveWiiReader);
		if( File )
			Close();
		appFree( RawBuffer );
		--OpenCount();
		unguard;
	}
	void Precache( INT HintCount )
	{
		if( HintCount>0 && Pos<Size && (Pos<BufferBase || Pos>=BufferBase+BufferCount) )
			Fill( Pos, HintCount );
	}
	void Seek( INT InPos )
	{
		guard(FArchiveWiiReader::Seek);
		check(InPos>=0);
		check(InPos<=Size);
		// The FILE position is not kept: every read seeks first.
		Pos = InPos;
		unguard;
	}
	INT Tell()
	{
		return Pos;
	}
	INT TotalSize()
	{
		return Size;
	}
	UBOOL Close()
	{
		guardSlow(FArchiveWiiReader::Close);
		if( File )
			fclose( File );
		File = NULL;
		return !ArIsError;
		unguardSlow;
	}
	void Serialize( void* V, INT Length )
	{
		guardSlow(FArchiveWiiReader::Serialize);
		if( Length>Size-Pos )
		{
			ArIsError = 1;
			Error->Logf( TEXT("ReadFile beyond EOF %i+%i/%i"), Pos, Length, Size );
			return;
		}
		while( Length>0 )
		{
			if( Pos<BufferBase || Pos>=BufferBase+BufferCount )
			{
				if( Length>=BufferBytes )
				{
					// Large reads bypass the buffer, which stays valid for later small reads.
					if( fseek(File,Pos,SEEK_SET) || fread(V,Length,1,File)!=1 )
					{
						ArIsError = 1;
						Error->Logf( TEXT("fread failed: Length=%i Error=%i"), Length, ferror(File) );
						return;
					}
					Pos += Length;
					return;
				}
				if( !Fill(Pos,Length) )
					return;
			}
			INT Copy = Min( Length, BufferBase+BufferCount-Pos );
			appMemcpy( V, Buffer+Pos-BufferBase, Copy );
			Pos    += Copy;
			Length -= Copy;
			V       = (BYTE*)V + Copy;
		}
		unguardSlow;
	}

	static INT PeakOpenReaders()
	{
		return PeakCount();
	}

private:
	static INT& OpenCount()
	{
		static INT Count = 0;
		return Count;
	}
	static INT& PeakCount()
	{
		static INT Count = 0;
		return Count;
	}

	// Reads the sector holding Offset into the buffer; 0 on error or past EOF.
	// Want is the caller's remaining byte count; sequential reads grow FillBytes.
	UBOOL Fill( INT Offset, INT Want )
	{
		INT Aligned = Offset & ~(SectorBytes-1);
		if( BufferCount>0 && Aligned==BufferBase+BufferCount )
			FillBytes = Min( FillBytes*2, (INT)BufferBytes );
		else
			FillBytes = MinFillBytes;
		// A read longer than FillBytes covers Want; Serialize refills any rest.
		INT Needed    = (Offset-Aligned+Want+SectorBytes-1) & ~(SectorBytes-1);
		INT ReadBytes = Min( Max(FillBytes,Needed), (INT)BufferBytes );
		BufferBase  = Aligned;
		BufferCount = 0;
		if( fseek(File,Aligned,SEEK_SET) )
		{
			ArIsError = 1;
			Error->Logf( TEXT("seek Failed %i/%i"), Aligned, Size );
			return 0;
		}
		size_t Got = fread( Buffer, 1, ReadBytes, File );
		if( ferror(File) )
		{
			ArIsError = 1;
			Error->Logf( TEXT("fread failed: Offset=%i Error=%i"), Aligned, ferror(File) );
			return 0;
		}
		BufferCount = (INT)Got;
		if( Offset<BufferBase+BufferCount )
			return 1;
		ArIsError = 1;
		Error->Logf( TEXT("ReadFile beyond EOF %i/%i"), Offset, Size );
		return 0;
	}

protected:
	FILE*			File;
	FOutputDevice*	Error;
	INT				Size;
	INT				Pos;
	INT				BufferBase;
	INT				BufferCount;
	INT				FillBytes;
	BYTE*			RawBuffer;
	BYTE*			Buffer;
};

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
	FArchive* CreateFileReader( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
	{
		guard(FFileManagerWii::CreateFileReader);
		FILE* File = fopen( TCHAR_TO_ANSI(Filename), TCHAR_TO_ANSI(TEXT("rb")) );
		if( !File )
		{
			if( Flags & FILEREAD_NoFail )
				appErrorf( TEXT("Failed to read file: %s"), Filename );
			return NULL;
		}
		setvbuf( File, NULL, _IONBF, 0 );
		fseek( File, 0, SEEK_END );
		return new(TEXT("WiiFileReader"))FArchiveWiiReader( File, Error, ftell(File) );
		unguard;
	}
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
