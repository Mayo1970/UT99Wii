#include "CorePrivate.h"
#include "UnEndianDump.h"

static FEndianDumpBulkCallback GEndianDumpBulkCallback = NULL;
static FEndianDumpSelfTestCallback GEndianDumpSelfTestCallback = NULL;

void appSetEndianDumpCallbacks( FEndianDumpBulkCallback BulkCallback, FEndianDumpSelfTestCallback SelfTestCallback )
{
	GEndianDumpBulkCallback = BulkCallback;
	GEndianDumpSelfTestCallback = SelfTestCallback;
}

class FEndianDumpHashArchive : public FArchive
{
public:
	FEndianDumpHashArchive()
	: Hash(2166136261u)
	{
		ArIsSaving = 1;
		ArIsPersistent = 1;
	}
	void Serialize( void* V, INT Length )
	{
		const BYTE* Data = (const BYTE*)V;
		for( INT i=0; i<Length; i++ )
			AddByte( Data[i] );
	}
	FArchive& operator<<( FName& Name )
	{
		AddByte( 0xf1 );
		AddText( *Name );
		return *this;
	}
	FArchive& operator<<( UObject*& Object )
	{
		AddByte( 0xf2 );
		if( Object )
		{
			AddText( Object->GetClass()->GetPathName() );
			AddText( Object->GetPathName() );
		}
		else
		{
			AddText( TEXT("None") );
		}
		return *this;
	}
	DWORD GetHash() const
	{
		return Hash;
	}
private:
	DWORD Hash;
	void AddByte( BYTE B )
	{
		Hash = (Hash ^ B) * 16777619u;
	}
	void AddText( const TCHAR* Text )
	{
		DWORD Length = appStrlen( Text );
		for( INT i=0; i<4; i++ )
			AddByte( (BYTE)(Length >> (i*8)) );
		for( DWORD i=0; i<Length; i++ )
			AddByte( (BYTE)Text[i] );
	}
};

static FString DescribePackageIndex( ULinkerLoad* Linker, INT Index )
{
	if( Index > 0 )
		return Linker->GetExportFullName( Index-1 );
	if( Index < 0 )
		return Linker->GetImportFullName( -Index-1 );
	return TEXT("None");
}

static void HashValues( UStruct* Struct, BYTE* Data, FArchive& Ar )
{
	for( TFieldIterator<UProperty> It(Struct); It; ++It )
	{
		// InternalTime overlays UBitmap::LastUpdateTime, which holds the load time.
		if( appStricmp(It->GetName(),TEXT("InternalTime"))!=0 && It->ShouldSerializeValue(Ar) )
			for( INT i=0; i<It->ArrayDim; i++ )
				It->SerializeItem( Ar, Data + It->Offset + i*It->ElementSize );
	}
}

static DWORD HashScript( UStruct* Struct )
{
	FEndianDumpHashArchive Ar;
	INT iCode = 0;
	while( iCode < Struct->Script.Num() )
		Struct->SerializeExpr( iCode, Ar );
	return iCode == Struct->Script.Num() ? Ar.GetHash() : 0;
}

static UBOOL DumpLoadedBulkObjects( FOutputDevice& Out )
{
	TArray<ULinkerLoad*> Linkers;
	for( TObjectIterator<ULinkerLoad> It; It; ++It )
		Linkers.AddItem( *It );
	for( INT i=0; i<Linkers.Num(); i++ )
		for( INT j=i+1; j<Linkers.Num(); j++ )
			if( appStricmp(Linkers(i)->LinkerRoot->GetName(),Linkers(j)->LinkerRoot->GetName()) > 0 )
				Exchange( Linkers(i), Linkers(j) );

	for( INT i=0; i<Linkers.Num(); i++ )
	{
		ULinkerLoad* Linker = Linkers(i);
		Out.Logf( TEXT("BULK_PACKAGE\t%s"), Linker->LinkerRoot->GetName() );
		for( INT j=0; j<Linker->ExportMap.Num(); j++ )
		{
			UObject* Object = Linker->ExportMap(j)._Object;
			if( Object && GEndianDumpBulkCallback && !GEndianDumpBulkCallback(Object,Out) )
				return 0;
		}
	}
	return 1;
}

UBOOL appDumpPackageEndianTree( UObject* Package, FOutputDevice& Out )
{
	if( !Package )
		return 0;
	UObject::BeginLoad();
	ULinkerLoad* Linker = UObject::GetPackageLinker( Package, NULL, LOAD_NoWarn, NULL, NULL );
	UObject::EndLoad();
	if( !Linker )
		return 0;

	Out.Logf( TEXT("UTW_ENDIAN_DUMP_BEGIN\t%s"), Package->GetPathName() );
	for( INT i=0; i<Linker->NameMap.Num(); i++ )
		Out.Logf( TEXT("NAME\t%i\t%s"), i, *Linker->NameMap(i) );
	for( INT i=0; i<Linker->ImportMap.Num(); i++ )
	{
		FObjectImport& Import = Linker->ImportMap(i);
		Out.Logf( TEXT("IMPORT\t%i\t%s\t%s\t%s\t%s"), i, *Import.ClassPackage, *Import.ClassName,
			*DescribePackageIndex(Linker,Import.PackageIndex), *Import.ObjectName );
	}
	for( INT i=0; i<Linker->ExportMap.Num(); i++ )
	{
		FObjectExport& Export = Linker->ExportMap(i);
		Out.Logf( TEXT("EXPORT\t%i\t%s\t%s\t%s\t%s\t%08x\t%i"), i,
			*Linker->GetExportClassPackage(i), *Linker->GetExportClassName(i),
			*DescribePackageIndex(Linker,Export.PackageIndex), *Export.ObjectName,
			Export.ObjectFlags, Export.SerialSize );
		UStruct* Struct = Cast<UStruct>( Export._Object );
		if( Struct )
		{
			// HashScript reuses GetPathName's static buffer, so hash before taking the name.
			DWORD Hash = HashScript( Struct );
			Out.Logf( TEXT("SCRIPT\t%s\t%i\t%08x"), Struct->GetPathName(), Struct->Script.Num(), Hash );
			for( TFieldIterator<UProperty> It(Struct); It; ++It )
				Out.Logf( TEXT("PROPERTY\t%s\t%s\t%s\t%i\t%08x"), Struct->GetPathName(),
					It->GetName(), It->GetClass()->GetName(), It->ArrayDim, It->PropertyFlags );
		}
		if( Export._Object )
		{
			UObject* Obj = Export._Object;
			UClass* Class = Cast<UClass>( Obj );
			FEndianDumpHashArchive Ar;
			if( Class && Class->Defaults.Num() )
				HashValues( Class, &Class->Defaults(0), Ar );
			else if( !Class )
				HashValues( Obj->GetClass(), (BYTE*)Obj, Ar );
			DWORD Hash = Ar.GetHash();
			Out.Logf( TEXT("VALUES\t%s\t%08x"), Obj->GetPathName(), Hash );
		}
	}
	Out.Logf( TEXT("UTW_ENDIAN_DUMP_END\t%s"), Package->GetPathName() );
	return 1;
}

class FEndianDumpFileOutput : public FOutputDevice
{
public:
	FEndianDumpFileOutput( FILE* InFile )
	: File( InFile )
	{}
	void Serialize( const TCHAR* V, EName Event )
	{
		fputs( appToAnsi(V), File );
		fputc( '\n', File );
	}
private:
	FILE* File;
};

// Runs scripts from the loaded packages, so the diff also covers bytecode execution.
static UBOOL RunScripts( FOutputDevice& Out )
{
	UClass* HelloClass = FindObject<UClass>( NULL, TEXT("Core.HelloWorldCommandlet") );
	UClass* MessageClass = FindObject<UClass>( NULL, TEXT("BotPack.MultiKillMessage") );
	if( !HelloClass || !MessageClass )
		return 0;

	FOutputDevice* SavedLog = GLog;
	GLog = &Out;
	UCommandlet* Hello = ConstructObject<UCommandlet>( HelloClass );
	Hello->ParseParms( TEXT("intparm=305419896 strparm=endian") );
	Hello->eventMain( FString(TEXT("parms")) );
	GLog = SavedLog;

	UObject* Message = MessageClass->GetDefaultObject();
	UFunction* Func = Message->FindFunctionChecked( FName(TEXT("GetString")) );
	for( INT Switch=0; Switch<12; Switch++ )
	{
		BYTE Parms[256];
		check(Func->ParmsSize<=ARRAY_COUNT(Parms));
		appMemzero( Parms, sizeof(Parms) );
		*(INT*)Parms = Switch;
		// AActor::ProcessEvent needs a level, so call the base version.
		Message->UObject::ProcessEvent( Func, Parms );
		FString& Result = *(FString*)(Parms + Func->ReturnValueOffset);
		Out.Logf( TEXT("RUN\t%s\t%i\t%s"), Func->GetPathName(), Switch, *Result );
		Result.Empty();
	}
	return 1;
}

UBOOL appEndianDumpPackages( const TCHAR* const* Files, INT Count, const TCHAR* OutPath )
{
	FILE* File = fopen( appToAnsi(OutPath), "wb" );
	if( !File )
		return 0;
	FEndianDumpFileOutput Out( File );
	// Both sides run without an ini, so use the stock UT search paths relative to System.
	if( GSys->Paths.Num()==0 )
	{
		new(GSys->Paths)FString(TEXT("*.u"));
		new(GSys->Paths)FString(TEXT("../Maps/*.unr"));
		new(GSys->Paths)FString(TEXT("../Textures/*.utx"));
		new(GSys->Paths)FString(TEXT("../Sounds/*.uax"));
		new(GSys->Paths)FString(TEXT("../Music/*.umx"));
	}
	// Lazy bulk data (mips, sounds) is loaded and unloaded one array at a time by the bulk dump.
	GLazyLoad = 1;
	UBOOL Result = 1;
	if( GEndianDumpSelfTestCallback )
		GEndianDumpSelfTestCallback( Out );
	for( INT i=0; i<Count && Result; i++ )
	{
		Result = appDumpPackageEndianTree( UObject::LoadPackage( NULL, Files[i], LOAD_NoFail ), Out );
		fflush( File );
	}
	if( Result )
		Result = DumpLoadedBulkObjects( Out );
	if( Result )
		Result = RunScripts( Out );
	fclose( File );
	return Result;
}
