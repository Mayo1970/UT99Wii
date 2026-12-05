#ifdef PLATFORM_WII

#include "Core.h"
#include "Engine.h"
#include "UnCon.h"
#include "WiiDrv.h"
#include "WiiInput.h"
#include "../../IpDrv/Src/IpDrvPrivate.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <ogc/lwp_watchdog.h>

enum EWiiNetTestPhase
{
	NET_HOST_WAIT_READY,
	NET_HOST_WAIT_A,
	NET_HOST_OBSERVE_A,
	NET_HOST_WAIT_SECOND,
	NET_HOST_OBSERVE_B,
	NET_HOST_WAIT_TRAVEL,
	NET_HOST_WAIT_REJOIN,
	NET_HOST_WAIT_FINAL_LEAVE,
	NET_CLIENT_WAIT_LINKS,
	NET_CLIENT_WAIT_A,
	NET_CLIENT_PLAY_A,
	NET_CLIENT_WAIT_DISCONNECT_A,
	NET_CLIENT_OPEN_BROWSER,
	NET_CLIENT_WAIT_BROWSER,
	NET_CLIENT_WAIT_B,
	NET_CLIENT_PLAY_B,
	NET_CLIENT_WAIT_DISCONNECT_B
};

static TCHAR GNetTestCommandLine[512];
static char GNetTestRole[16];
static char GNetTestHostName[128];
static char GNetTestHostIP[32];
static UBOOL GNetTestIsHost;
static UBOOL GNetTestInitialized;
static UBOOL GNetTestDone;
static UBOOL GNetTestPassed;
static UBOOL GNetTestLinksPassed;
static EWiiNetTestPhase GNetTestPhase;
static DOUBLE GNetTestPhaseStart;
static UGameEngine* GNetTestEngine;
static ULevel* GNetTestLevel;
static AUdpLink* GNetTestUdpReader;
static AUdpLink* GNetTestUdpWriter;
static ATcpLink* GNetTestTcpListener;
static ATcpLink* GNetTestTcpClient;
static AInternetLink* GNetTestResolveActor;
static UBOOL GNetTestUdpSent;
static UBOOL GNetTestUdpReceived;
static UBOOL GNetTestTcpSent;
static UBOOL GNetTestTcpReceived;
static FWiiRawPads GNetTestRawPads;
static APlayerPawn* GNetTestRemotePawn;
static FVector GNetTestRemoteStart;
static APlayerPawn* GNetTestFirstRemote;
static UBOOL GNetTestRemoteMoved;
static UBOOL GNetTestRemoteFired;
static UBOOL GNetTestRemoteChatted;
static APlayerPawn* GNetTestClientPawn;
static FVector GNetTestClientLast;
static FLOAT GNetTestClientPath;
static UBOOL GNetTestClientMoved;
static UBOOL GNetTestClientFired;
static APawn* GNetTestBotPawn;
static FVector GNetTestBotStart;
static FLOAT GNetTestBotPath;
static UBOOL GNetTestBotMoved;
static UBOOL GNetTestScoreSeen;
static UBOOL GNetTestChatSent;
static UBOOL GNetTestTravelSeen;
static SOCKET GNetTestPositionSocket = INVALID_SOCKET;
static sockaddr_in GNetTestPositionTarget;
static DOUBLE GNetTestPositionSentAt;
static INT GNetTestPositionSamples;
static INT GNetTestPositionHits;

static void WiiNetTestFail( const TCHAR* What )
{
	if( !GNetTestDone )
	{
		WiiInputSetTestOverride( NULL );
		if( GNetTestPositionSocket > 0 )
		{
			closesocket( GNetTestPositionSocket );
			GNetTestPositionSocket = INVALID_SOCKET;
		}
		printf( "UTW_NET FAIL %s\n", appToAnsi(What) );
		GNetTestDone = 1;
		GNetTestPassed = 0;
	}
}

static void WiiNetTestPass()
{
	if( !GNetTestDone )
	{
		WiiInputSetTestOverride( NULL );
		if( GNetTestPositionSocket > 0 )
		{
			closesocket( GNetTestPositionSocket );
			GNetTestPositionSocket = INVALID_SOCKET;
		}
		printf( "UTW_NET PASS\n" );
		GNetTestDone = 1;
		GNetTestPassed = 1;
	}
}

static void WiiNetTestReadConfig()
{
	char Filename[1024];
	appMemzero( GNetTestRole, sizeof(GNetTestRole) );
	appStrcpy( GNetTestHostName, "uthost" );
	appStrcpy( GNetTestHostIP, "127.0.0.1" );
	snprintf( Filename, sizeof(Filename), "%sUnrealTournament.ini", appBaseDir() );
	FILE* File = fopen( Filename, "rb" );
	if( !File )
		return;
	char Line[512];
	UBOOL InSection = 0;
	while( fgets(Line,sizeof(Line),File) )
	{
		INT Length = strlen(Line);
		while( Length>0 && (Line[Length-1]=='\r' || Line[Length-1]=='\n') )
			Line[--Length] = 0;
		char* Start = Line;
		while( *Start==' ' || *Start=='\t' ) ++Start;
		if( *Start=='[' )
		{
			InSection = strcasecmp( Start, "[UT99Wii.NetTest]" )==0;
			continue;
		}
		if( !InSection || !*Start || *Start==';' )
			continue;
		char* Equals = strchr( Start, '=' );
		if( !Equals )
			continue;
		*Equals++ = 0;
		char* End = Start + strlen(Start);
		while( End>Start && (End[-1]==' ' || End[-1]=='\t') ) *--End = 0;
		while( *Equals==' ' || *Equals=='\t' ) ++Equals;
		if( strcasecmp(Start,"Role")==0 )
			strncpy( GNetTestRole, Equals, sizeof(GNetTestRole)-1 );
		else if( strcasecmp(Start,"HostName")==0 )
			strncpy( GNetTestHostName, Equals, sizeof(GNetTestHostName)-1 );
		else if( strcasecmp(Start,"HostIP")==0 )
			strncpy( GNetTestHostIP, Equals, sizeof(GNetTestHostIP)-1 );
	}
	fclose( File );
}

const TCHAR* WiiNetTestStartupCommandLine()
{
	WiiNetTestReadConfig();
	if( strcasecmp(GNetTestRole,"host")==0 )
		appSprintf( GNetTestCommandLine, TEXT("DM-Deck16][?Game=Botpack.DeathMatchPlus?Listen?NumBots=2?TimeLimit=0?FragLimit=0 INI=UnrealTournament.ini USERINI=User.ini") );
	else
		appSprintf( GNetTestCommandLine, TEXT("Entry INI=UnrealTournament.ini USERINI=User.ini") );
	return GNetTestCommandLine;
}

static void WiiNetTestPumpWait()
{
	WiiDrvPump();
	usleep( 10000 );
}

static UBOOL WiiNetTestBytesMatch( FBitWriter& Writer, const BYTE* Expected, INT Count, INT Bits )
{
	if( Writer.GetNumBits()!=Bits || Writer.GetNumBytes()!=Count )
		return 0;
	for( INT i=0; i<Count; ++i )
		if( Writer.GetData()[i]!=Expected[i] )
			return 0;
	return 1;
}

static UBOOL WiiNetTestBitStreams()
{
	BYTE ExpectedInt[4] = {0x78,0x56,0x34,0x12};
	FBitWriter IntWriter( 32 );
	INT IntValue = 0x12345678;
	IntWriter << IntValue;
	if( !WiiNetTestBytesMatch(IntWriter,ExpectedInt,4,32) ) return 0;

	BYTE ExpectedFloat[4] = {0x00,0x00,0x80,0x3f};
	FBitWriter FloatWriter( 32 );
	FLOAT FloatValue = 1.0f;
	FloatWriter << FloatValue;
	if( !WiiNetTestBytesMatch(FloatWriter,ExpectedFloat,4,32) ) return 0;

	BYTE ExpectedWord[2] = {0xb2,0xa1};
	FBitWriter WordWriter( 16 );
	_WORD WordValue = 0xa1b2;
	WordWriter << WordValue;
	if( !WiiNetTestBytesMatch(WordWriter,ExpectedWord,2,16) ) return 0;

	BYTE ExpectedBits[1] = {0x0d};
	FBitWriter BitsWriter( 8 );
	DWORD SmallValue = 5;
	BitsWriter.SerializeInt( SmallValue, 10 );
	BitsWriter.WriteBit( 1 );
	BitsWriter.WriteBit( 0 );
	if( !WiiNetTestBytesMatch(BitsWriter,ExpectedBits,1,5) ) return 0;

	BYTE ExpectedString[3] = {2,'A',0};
	FBitWriter StringWriter( 24 );
	FString StringValue(TEXT("A"));
	StringWriter << StringValue;
	if( !WiiNetTestBytesMatch(StringWriter,ExpectedString,3,24) ) return 0;

	BYTE ExpectedGuid[16] = {0x78,0x56,0x34,0x12,0xef,0xcd,0xab,0x90,0xde,0xc0,0xad,0x0b,0xaa,0x55,0xaa,0x55};
	FBitWriter GuidWriter( 128 );
	FGuid GuidValue( 0x12345678,0x90abcdef,0x0badc0de,0x55aa55aa );
	GuidWriter << GuidValue;
	if( !WiiNetTestBytesMatch(GuidWriter,ExpectedGuid,16,128) ) return 0;

	UStructProperty* VectorProperty = FindField<UStructProperty>( AActor::StaticClass(), TEXT("Location") );
	UStructProperty* RotatorProperty = FindField<UStructProperty>( AActor::StaticClass(), TEXT("Rotation") );
	if( !VectorProperty || !RotatorProperty ) return 0;
	BYTE ExpectedVector[2] = {0x51,0x1d};
	FVector VectorValue(1,-2,3);
	FBitWriter VectorWriter( 32 );
	VectorProperty->NetSerializeItem( VectorWriter, NULL, &VectorValue );
	if( !WiiNetTestBytesMatch(VectorWriter,ExpectedVector,2,13) ) return 0;
	FVector VectorRead(0,0,0);
	FBitReader VectorReader( VectorWriter.GetData(), VectorWriter.GetNumBits() );
	VectorProperty->NetSerializeItem( VectorReader, NULL, &VectorRead );
	if( VectorRead.X!=1 || VectorRead.Y!=-2 || VectorRead.Z!=3 || VectorReader.GetError() ) return 0;

	BYTE ExpectedRotator[3] = {0x25,0xd2,0x00};
	FRotator RotatorValue(0x1200,0x3400,0);
	FBitWriter RotatorWriter( 32 );
	RotatorProperty->NetSerializeItem( RotatorWriter, NULL, &RotatorValue );
	if( !WiiNetTestBytesMatch(RotatorWriter,ExpectedRotator,3,19) ) return 0;
	FRotator RotatorRead(0,0,0);
	FBitReader RotatorReader( RotatorWriter.GetData(), RotatorWriter.GetNumBits() );
	RotatorProperty->NetSerializeItem( RotatorReader, NULL, &RotatorRead );
	return RotatorRead.Pitch==0x1200 && RotatorRead.Yaw==0x3400 && RotatorRead.Roll==0 && !RotatorReader.GetError();
}

static UBOOL WiiNetTestNonBlocking( SOCKET Socket )
{
	DWORD NonBlocking = 1;
	return ioctlsocket( Socket, FIONBIO, &NonBlocking )==0;
}

static UBOOL WiiNetTestReadable( SOCKET Socket, DOUBLE Timeout )
{
	DOUBLE End = appSeconds() + Timeout;
	while( appSeconds()<End )
	{
		fd_set ReadSet;
		FD_ZERO( &ReadSet );
		FD_SET( Socket, &ReadSet );
		TIMEVAL Wait = {0,0};
		INT Result = select( Socket+1, &ReadSet, NULL, NULL, &Wait );
		if( Result>0 && FD_ISSET(Socket,&ReadSet) )
			return 1;
		if( Result==SOCKET_ERROR && WSAGetLastError()!=EAGAIN )
			return 0;
		WiiNetTestPumpWait();
	}
	return 0;
}

static UBOOL WiiNetTestRawSockets()
{
	FString NetworkError;
	if( !InitSockets(NetworkError) )
		return 0;
	SOCKET Invalid = 0;
	char Byte = 0;
	errno = 0;
	if( recv(Invalid,&Byte,1,0)!=SOCKET_ERROR || errno!=EBADF )
		return 0;
	in_addr Numeric = gethostbyname( "192.0.2.1" );
	if( Numeric.s_addr!=inet_addr("192.0.2.1") )
		return 0;
	in_addr Host = WiiSocketGetHostIP();
	if( !Host.s_addr )
		return 0;

	SOCKET Udp = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
	if( Udp<=0 || !WiiNetTestNonBlocking(Udp) ) return 0;
	INT Option = 1;
	LINGER Ling = {1,0};
	if( setsockopt(Udp,SOL_SOCKET,SO_BROADCAST,(char*)&Option,sizeof(Option))!=0 ||
		setsockopt(Udp,SOL_SOCKET,SO_SNDBUF,(char*)&Option,sizeof(Option))!=0 ||
		setsockopt(Udp,SOL_SOCKET,SO_RCVBUF,(char*)&Option,sizeof(Option))!=0 ||
		setsockopt(Udp,SOL_SOCKET,SO_REUSEADDR,(char*)&Option,sizeof(Option))!=0 ||
		setsockopt(Udp,SOL_SOCKET,SO_LINGER,(char*)&Ling,sizeof(Ling))!=0 )
	{
		closesocket( Udp );
		return 0;
	}
	sockaddr_in Local;
	appMemzero( &Local, sizeof(Local) );
	Local.sin_family = AF_INET;
	Local.sin_addr.s_addr = htonl( INADDR_ANY );
	Local.sin_port = 0;
	if( bind(Udp,(sockaddr*)&Local,sizeof(Local))!=0 ) { closesocket(Udp); return 0; }
	unsigned int LocalSize = sizeof(Local);
	if( getsockname(Udp,(sockaddr*)&Local,&LocalSize)!=0 ) { closesocket(Udp); return 0; }
	char EmptyBuffer[8];
	errno = 0;
	if( recvfrom(Udp,EmptyBuffer,sizeof(EmptyBuffer),0,NULL,NULL)!=SOCKET_ERROR || errno!=EAGAIN )
	{
		closesocket( Udp );
		return 0;
	}
	sockaddr_in Target;
	appMemzero( &Target, sizeof(Target) );
	Target.sin_family = AF_INET;
	Target.sin_addr = Host;
	Target.sin_port = Local.sin_port;
	const char* UdpMessage = "UTW_NET_UDP";
	if( sendto(Udp,UdpMessage,strlen(UdpMessage),0,(sockaddr*)&Target,sizeof(Target))!=(INT)strlen(UdpMessage) ||
		!WiiNetTestReadable(Udp,5.0) )
	{
		closesocket( Udp );
		return 0;
	}
	char UdpBuffer[64];
	INT UdpCount = recvfrom( Udp, UdpBuffer, sizeof(UdpBuffer)-1, 0, NULL, NULL );
	if( UdpCount<=0 ) { closesocket(Udp); return 0; }
	UdpBuffer[UdpCount] = 0;
	closesocket( Udp );
	if( strcmp(UdpBuffer,UdpMessage)!=0 ) return 0;

	SOCKET Listener = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
	SOCKET Client = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
	if( Listener<=0 || Client<=0 || !WiiNetTestNonBlocking(Listener) || !WiiNetTestNonBlocking(Client) )
	{
		if( Listener>0 ) closesocket( Listener );
		if( Client>0 ) closesocket( Client );
		return 0;
	}
	appMemzero( &Local, sizeof(Local) );
	Local.sin_family = AF_INET;
	Local.sin_addr.s_addr = htonl( INADDR_ANY );
	Local.sin_port = 0;
	if( bind(Listener,(sockaddr*)&Local,sizeof(Local))!=0 || listen(Listener,2)!=0 )
	{
		closesocket( Listener ); closesocket( Client ); return 0;
	}
	SOCKADDR_IN Foreign;
	unsigned int ForeignSize = sizeof(Foreign);
	errno = 0;
	if( accept(Listener,(sockaddr*)&Foreign,&ForeignSize)!=INVALID_SOCKET || errno!=EAGAIN )
	{
		closesocket( Listener ); closesocket( Client ); return 0;
	}
	LocalSize = sizeof(Local);
	if( getsockname(Listener,(sockaddr*)&Local,&LocalSize)!=0 )
	{
		closesocket( Listener ); closesocket( Client ); return 0;
	}
	Target = Local;
	Target.sin_addr = Host;
	DOUBLE ConnectEnd = appSeconds()+5.0;
	UBOOL Connected = 0;
	while( appSeconds()<ConnectEnd && !Connected )
	{
		INT Result = connect( Client, (sockaddr*)&Target, sizeof(Target) );
		if( Result==0 || WSAGetLastError()==EISCONN )
			Connected = 1;
		else if( WSAGetLastError()!=EAGAIN && WSAGetLastError()!=EINPROGRESS && WSAGetLastError()!=EALREADY )
			break;
		if( !Connected ) WiiNetTestPumpWait();
	}
	SOCKET Accepted = INVALID_SOCKET;
	DOUBLE AcceptEnd = appSeconds()+5.0;
	while( Connected && Accepted==INVALID_SOCKET && appSeconds()<AcceptEnd )
	{
		SOCKADDR_IN Foreign;
		unsigned int ForeignSize = sizeof(Foreign);
		Accepted = accept( Listener, (sockaddr*)&Foreign, &ForeignSize );
		if( Accepted==INVALID_SOCKET && WSAGetLastError()!=EAGAIN && WSAGetLastError()!=EINPROGRESS )
			break;
		if( Accepted==INVALID_SOCKET ) WiiNetTestPumpWait();
	}
	UBOOL TcpOk = 0;
	if( Accepted>0 && WiiNetTestNonBlocking(Accepted) )
	{
		const char* TcpMessage = "UTW_NET_TCP";
		if( send(Client,TcpMessage,strlen(TcpMessage),0)==(INT)strlen(TcpMessage) && WiiNetTestReadable(Accepted,5.0) )
		{
			char TcpBuffer[64];
			INT Count = recv(Accepted,TcpBuffer,sizeof(TcpBuffer)-1,0);
			if( Count>0 )
			{
				TcpBuffer[Count] = 0;
				TcpOk = strcmp(TcpBuffer,TcpMessage)==0;
				if( TcpOk && send(Accepted,"UTW_NET_ACK",11,0)==11 && WiiNetTestReadable(Client,5.0) )
				{
					Count = recv(Client,TcpBuffer,sizeof(TcpBuffer)-1,0);
					if( Count<=0 ) TcpOk = 0;
					else { TcpBuffer[Count]=0; TcpOk = strcmp(TcpBuffer,"UTW_NET_ACK")==0; }
				}
				else TcpOk = 0;
			}
		}
	}
	if( Accepted>0 ) closesocket( Accepted );
	closesocket( Listener );
	closesocket( Client );
	return TcpOk;
}

static UProperty* WiiNetTestProperty( UObject* Object, const TCHAR* Name )
{
	return Object ? FindField<UProperty>( Object->GetClass(), Name ) : NULL;
}

static FString WiiNetTestStringProperty( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiNetTestProperty( Object, Name );
	return Property && Property->IsA(UStrProperty::StaticClass()) ? *(FString*)((BYTE*)Object+Property->Offset) : FString(TEXT(""));
}

static INT WiiNetTestIntProperty( UObject* Object, const TCHAR* Name, INT Default=0 )
{
	UProperty* Property = WiiNetTestProperty( Object, Name );
	return Property ? *(INT*)((BYTE*)Object+Property->Offset) : Default;
}

static UObject* WiiNetTestObjectProperty( UObject* Object, const TCHAR* Name )
{
	UProperty* Property = WiiNetTestProperty( Object, Name );
	return Property && Property->IsA(UObjectProperty::StaticClass()) ? *(UObject**)((BYTE*)Object+Property->Offset) : NULL;
}

static INT WiiNetTestCall( UObject* Object, const TCHAR* Name, const TCHAR* StringArg=NULL, const FIpAddr* AddressArg=NULL, const INT* IntArgs=NULL, INT NumIntArgs=0, FString* OutString=NULL, FIpAddr* OutAddress=NULL, UObject** OutObject=NULL )
{
	if( OutString ) *OutString = TEXT("");
	if( OutAddress ) appMemzero( OutAddress, sizeof(*OutAddress) );
	if( OutObject ) *OutObject = NULL;
	if( !Object ) return INDEX_NONE;
	UFunction* Function = Object->FindFunction( FName(Name,FNAME_Find) );
	if( !Function || Function->ParmsSize>(INT)sizeof(DWORD)*512 ) return INDEX_NONE;
	DWORD Parms[512];
	appMemzero( Parms, sizeof(Parms) );
	INT IntIndex = 0;
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags&CPF_Parm); ++It )
	{
		if( It->PropertyFlags&CPF_ReturnParm ) continue;
		BYTE* Value = (BYTE*)Parms + It->Offset;
		if( It->IsA(UStrProperty::StaticClass()) )
			*(FString*)Value = StringArg ? StringArg : TEXT("");
		else if( UStructProperty* Struct = Cast<UStructProperty>(*It) )
		{
			if( Struct->Struct->GetFName()==FName(TEXT("IpAddr"),FNAME_Find) && AddressArg )
				appMemcpy( Value, AddressArg, sizeof(FIpAddr) );
		}
		else if( It->IsA(UIntProperty::StaticClass()) )
		{
			if( IntArgs && IntIndex<NumIntArgs ) *(INT*)Value = IntArgs[IntIndex];
			++IntIndex;
		}
	}
	Object->ProcessEvent( Function, Parms );
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags&CPF_Parm); ++It )
	{
		BYTE* Value = (BYTE*)Parms + It->Offset;
		if( It->PropertyFlags&CPF_ReturnParm )
		{
			if( OutObject && It->IsA(UObjectProperty::StaticClass()) )
				*OutObject = *(UObject**)Value;
			else if( OutString && It->IsA(UStrProperty::StaticClass()) )
				*OutString = *(FString*)Value;
			if( OutAddress && It->IsA(UStructProperty::StaticClass()) )
				appMemcpy( OutAddress, Value, sizeof(FIpAddr) );
		}
		else
		{
			if( OutString && It->GetFName()==FName(TEXT("Str"),FNAME_Find) && It->IsA(UStrProperty::StaticClass()) )
				*OutString = *(FString*)Value;
			if( OutAddress && It->GetFName()==FName(TEXT("Addr"),FNAME_Find) && It->IsA(UStructProperty::StaticClass()) )
				appMemcpy( OutAddress, Value, sizeof(FIpAddr) );
		}
	}
	UProperty* ReturnProperty = Function->GetReturnProperty();
	INT Result = ReturnProperty ? *(INT*)((BYTE*)Parms+ReturnProperty->Offset) : 1;
	if( ReturnProperty && ReturnProperty->IsA(UBoolProperty::StaticClass()) )
		Result = Result!=0;
	for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags&CPF_Parm); ++It )
		It->DestroyValue( (BYTE*)Parms+It->Offset );
	return Result;
}

static void WiiNetTestCloseActorSockets()
{
	if( GNetTestUdpReader && GNetTestUdpReader->Socket!=INVALID_SOCKET )
	{
		closesocket( GNetTestUdpReader->Socket );
		GNetTestUdpReader->Socket = INVALID_SOCKET;
	}
	if( GNetTestUdpWriter && GNetTestUdpWriter->Socket!=INVALID_SOCKET )
	{
		closesocket( GNetTestUdpWriter->Socket );
		GNetTestUdpWriter->Socket = INVALID_SOCKET;
	}
	if( GNetTestTcpListener )
	{
		if( GNetTestTcpListener->RemoteSocket!=INVALID_SOCKET ) closesocket( GNetTestTcpListener->RemoteSocket );
		if( GNetTestTcpListener->Socket!=INVALID_SOCKET ) closesocket( GNetTestTcpListener->Socket );
		GNetTestTcpListener->RemoteSocket = GNetTestTcpListener->Socket = INVALID_SOCKET;
		GNetTestTcpListener->LinkState = STATE_Initialized;
	}
	if( GNetTestTcpClient && GNetTestTcpClient->Socket!=INVALID_SOCKET )
	{
		closesocket( GNetTestTcpClient->Socket );
		GNetTestTcpClient->Socket = INVALID_SOCKET;
		GNetTestTcpClient->LinkState = STATE_Initialized;
	}
}

static UBOOL WiiNetTestStartActorLinks()
{
	// A native class has empty defaults until its script package is loaded.
	UObject::StaticLoadClass( AUdpLink::StaticClass(), NULL, TEXT("IpDrv.UdpLink"), NULL, LOAD_NoWarn, NULL );
	UObject::StaticLoadClass( ATcpLink::StaticClass(), NULL, TEXT("IpDrv.TcpLink"), NULL, LOAD_NoWarn, NULL );
	GNetTestUdpReader = Cast<AUdpLink>( GNetTestLevel->SpawnActor(AUdpLink::StaticClass()) );
	GNetTestUdpWriter = Cast<AUdpLink>( GNetTestLevel->SpawnActor(AUdpLink::StaticClass()) );
	GNetTestTcpListener = Cast<ATcpLink>( GNetTestLevel->SpawnActor(ATcpLink::StaticClass()) );
	GNetTestTcpClient = Cast<ATcpLink>( GNetTestLevel->SpawnActor(ATcpLink::StaticClass()) );
	if( !GNetTestUdpReader || !GNetTestUdpWriter || !GNetTestTcpListener || !GNetTestTcpClient ) return 0;
	GNetTestUdpReader->LinkMode = GNetTestUdpWriter->LinkMode = MODE_Text;
	GNetTestUdpReader->ReceiveMode = GNetTestUdpWriter->ReceiveMode = RMODE_Manual;
	GNetTestTcpListener->LinkMode = GNetTestTcpClient->LinkMode = MODE_Text;
	GNetTestTcpListener->ReceiveMode = GNetTestTcpClient->ReceiveMode = RMODE_Manual;
	INT ReaderArgs[1] = {0};
	INT ReaderPort = WiiNetTestCall( GNetTestUdpReader, TEXT("BindPort"), NULL, NULL, ReaderArgs, 1 );
	INT WriterPort = WiiNetTestCall( GNetTestUdpWriter, TEXT("BindPort"), NULL, NULL, ReaderArgs, 1 );
	INT ListenPort = WiiNetTestCall( GNetTestTcpListener, TEXT("BindPort"), NULL, NULL, ReaderArgs, 1 );
	INT ClientPort = WiiNetTestCall( GNetTestTcpClient, TEXT("BindPort"), NULL, NULL, ReaderArgs, 1 );
	if( ReaderPort<=0 || WriterPort<=0 || ListenPort<=0 || ClientPort<=0 ) { WiiNetTestFail(TEXT("BindPort")); return 0; }
	INT ListenResult = WiiNetTestCall( GNetTestTcpListener, TEXT("Listen") );
	if( !ListenResult ) return 0;
	in_addr LocalHost = WiiSocketGetHostIP();
	FIpAddr UdpAddress;
	UdpAddress.Addr = ntohl( LocalHost.s_addr );
	UdpAddress.Port = ReaderPort;
	if( WiiNetTestCall(GNetTestUdpWriter,TEXT("SendText"),TEXT("UTW_NET_ACTOR_UDP"),&UdpAddress)<=0 ) { WiiNetTestFail(TEXT("AUdpLink.SendText")); return 0; }
	GNetTestUdpSent = 1;
	FIpAddr TcpAddress;
	TcpAddress.Addr = ntohl( LocalHost.s_addr );
	TcpAddress.Port = ListenPort;
	if( WiiNetTestCall(GNetTestTcpClient,TEXT("Open"),NULL,&TcpAddress)<=0 ) { WiiNetTestFail(TEXT("ATcpLink.Open")); return 0; }
	GNetTestPhaseStart = appSeconds();
	return 1;
}

static UBOOL WiiNetTestActorLinksTick()
{
	if( !GNetTestUdpReceived )
	{
		FString Text;
		FIpAddr From;
		INT Count = WiiNetTestCall( GNetTestUdpReader, TEXT("ReadText"), NULL, NULL, NULL, 0, &Text, &From );
		if( Count>0 )
		{
			// UdpLink.ReadText does not end the text, so only the first characters count.
			if( Text.Left(17)!=TEXT("UTW_NET_ACTOR_UDP") ) { WiiNetTestFail(TEXT("UdpLink.ReadText text")); return 0; }
			GNetTestUdpReceived = 1;
		}
	}
	if( GNetTestTcpClient && GNetTestTcpClient->LinkState==STATE_Initialized ) { WiiNetTestFail(TEXT("TcpLink connect")); return 0; }
	if( GNetTestTcpClient && GNetTestTcpClient->LinkState==STATE_Connected && !GNetTestTcpSent )
	{
		if( WiiNetTestCall(GNetTestTcpClient,TEXT("SendText"),TEXT("UTW_NET_ACTOR_TCP"))<=0 ) { WiiNetTestFail(TEXT("TcpLink.SendText")); return 0; }
		GNetTestTcpSent = 1;
	}
	if( GNetTestTcpListener && GNetTestTcpListener->RemoteSocket!=INVALID_SOCKET && GNetTestTcpSent && !GNetTestTcpReceived )
	{
		FString Text;
		INT Count = WiiNetTestCall( GNetTestTcpListener, TEXT("ReadText"), NULL, NULL, NULL, 0, &Text );
		if( Count>0 )
		{
			if( Text!=TEXT("UTW_NET_ACTOR_TCP") ) { WiiNetTestFail(TEXT("TcpLink.ReadText text")); return 0; }
			GNetTestTcpReceived = 1;
		}
	}
	if( GNetTestUdpReceived && GNetTestTcpReceived )
	{
		GNetTestTcpListener->LinkState = STATE_ListenClosePending;
		GNetTestTcpListener->ShutdownConnection();
		GNetTestTcpClient->LinkState = STATE_ConnectClosePending;
		GNetTestTcpClient->ShutdownConnection();
		if( GNetTestTcpListener->RemoteSocket!=INVALID_SOCKET || GNetTestTcpClient->Socket!=INVALID_SOCKET ||
			GNetTestTcpListener->LinkState!=STATE_Initialized || GNetTestTcpClient->LinkState!=STATE_Initialized )
		{
			WiiNetTestFail( TEXT("TcpLink close") );
			return 0;
		}
		WiiNetTestCloseActorSockets();
		GNetTestLinksPassed = 1;
		return 1;
	}
	return appSeconds()-GNetTestPhaseStart<20.0;
}

static UBOOL WiiNetTestResolve( const TCHAR* Domain, UBOOL ExpectSuccess, const in_addr* Expected )
{
	UObject::StaticLoadClass( AUdpLink::StaticClass(), NULL, TEXT("IpDrv.UdpLink"), NULL, LOAD_NoWarn, NULL );
	if( !GNetTestResolveActor )
		GNetTestResolveActor = Cast<AInternetLink>( GNetTestLevel->SpawnActor(AUdpLink::StaticClass()) );
	if( !GNetTestResolveActor ) return 0;
	if( WiiNetTestCall(GNetTestResolveActor,TEXT("Resolve"),Domain)<=0 ) return 0;
	FResolveInfo* Info = GNetTestResolveActor->GetResolveInfo();
	if( !Info ) return 0;
	DOUBLE End = appSeconds()+20.0;
	while( !Info->Resolved() && appSeconds()<End )
		WiiNetTestPumpWait();
	if( !Info->Resolved() ) return 0;
	UBOOL Good = ExpectSuccess ? !Info->GetError() : Info->GetError()!=NULL;
	if( Good && ExpectSuccess && Expected )
		Good = Info->GetAddr().s_addr==Expected->s_addr;
	if( Good && !ExpectSuccess )
		Good = appStrstr(Info->GetError(),TEXT("Unknown"))==NULL;
	GNetTestResolveActor->Tick( 0.f, LEVELTICK_All );
	return Good && !GNetTestResolveActor->GetResolveInfo();
}

static UBOOL WiiNetTestStartPositionSocket( UBOOL Host, in_addr HostIP )
{
	GNetTestPositionSocket = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
	if( GNetTestPositionSocket<=0 || !WiiNetTestNonBlocking(GNetTestPositionSocket) )
		return 0;
	appMemzero( &GNetTestPositionTarget, sizeof(GNetTestPositionTarget) );
	GNetTestPositionTarget.sin_family = AF_INET;
	GNetTestPositionTarget.sin_addr = HostIP;
	GNetTestPositionTarget.sin_port = htons( 18721 );
	if( Host )
	{
		sockaddr_in Local;
		appMemzero( &Local, sizeof(Local) );
		Local.sin_family = AF_INET;
		Local.sin_addr.s_addr = htonl( INADDR_ANY );
		Local.sin_port = GNetTestPositionTarget.sin_port;
		if( bind(GNetTestPositionSocket,(sockaddr*)&Local,sizeof(Local))!=0 )
			return 0;
	}
	return 1;
}

static void WiiNetTestSendPosition( APlayerPawn* Pawn )
{
	if( !Pawn || GNetTestPositionSocket<=0 || appSeconds()-GNetTestPositionSentAt<0.25 )
		return;
	FLOAT Position[3] = { Pawn->Location.X, Pawn->Location.Y, Pawn->Location.Z };
	if( sendto(GNetTestPositionSocket,(char*)Position,sizeof(Position),0,(sockaddr*)&GNetTestPositionTarget,sizeof(GNetTestPositionTarget))==(INT)sizeof(Position) )
		GNetTestPositionSentAt = appSeconds();
}

static void WiiNetTestCheckPosition( APlayerPawn* Pawn )
{
	if( !Pawn || GNetTestPositionSocket<=0 )
		return;
	for( INT i=0; i<8; ++i )
	{
		FLOAT Position[3];
		INT Count = recvfrom( GNetTestPositionSocket, (char*)Position, sizeof(Position), 0, NULL, NULL );
		if( Count==SOCKET_ERROR )
			break;
		if( Count!=(INT)sizeof(Position) )
			continue;
		FLOAT X = Pawn->Location.X-Position[0];
		FLOAT Y = Pawn->Location.Y-Position[1];
		FLOAT Z = Pawn->Location.Z-Position[2];
		++GNetTestPositionSamples;
		// The client runs ahead of the server by one trip plus a tick: 400 units/s * 0.25 s.
		if( X*X+Y*Y+Z*Z<=10000.f )
			++GNetTestPositionHits;
	}
}

static UClass* WiiNetTestLoadClass( const TCHAR* Name )
{
	return UObject::StaticLoadClass( UObject::StaticClass(), NULL, Name, NULL, LOAD_NoWarn, NULL );
}

static UObject* WiiNetTestFindObject( UClass* Class )
{
	if( !Class ) return NULL;
	for( TObjectIterator<UObject> It; It; ++It )
		if( It->IsA(Class) && It->GetClass()->GetDefaultObject()!=*It )
			return *It;
	return NULL;
}

static INT WiiNetTestPlayerCount( ULevel* Level )
{
	INT Count = 0;
	for( INT i=0; Level && i<Level->Actors.Num(); ++i )
	{
		APlayerReplicationInfo* PRI = Cast<APlayerReplicationInfo>( Level->Actors(i) );
		if( PRI && !PRI->bDeleteMe && PRI->PlayerName.Len() ) ++Count;
	}
	return Count;
}

static void WiiNetTestDumpPlayers( ULevel* Level )
{
	for( INT i=0; Level && i<Level->Actors.Num(); ++i )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe && (Actor->IsA(APlayerReplicationInfo::StaticClass()) || Actor->IsA(APawn::StaticClass())) )
		{
			APlayerReplicationInfo* PRI = Cast<APlayerReplicationInfo>( Actor );
			APawn* Pawn = Cast<APawn>( Actor );
			const TCHAR* State = Pawn && Pawn->GetStateFrame() && Pawn->GetStateFrame()->StateNode ? Pawn->GetStateFrame()->StateNode->GetName() : TEXT("");
			printf( "UTW_NET actor %s health %d state %s role %d/%d at %d %d %d %s score %d\n", Actor->GetName(), Pawn ? Pawn->Health : 0, State, Actor->Role, Actor->RemoteRole,
				(INT)Actor->Location.X, (INT)Actor->Location.Y, (INT)Actor->Location.Z, PRI ? *PRI->PlayerName : "", PRI ? (INT)PRI->Score : 0 );
		}
	}
}

static APawn* WiiNetTestFindBot( ULevel* Level )
{
	static UClass* BotClass = NULL;
	if( !BotClass ) BotClass = WiiNetTestLoadClass( TEXT("Botpack.Bot") );
	if( !Level || !BotClass ) return NULL;
	for( INT i=0; i<Level->Actors.Num(); ++i )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe && Actor->IsA(BotClass) )
			return Cast<APawn>(Actor);
	}
	return NULL;
}

static APlayerPawn* WiiNetTestFindRemotePawn( ULevel* Level )
{
	if( !Level || !Level->NetDriver ) return NULL;
	for( INT i=0; i<Level->NetDriver->ClientConnections.Num(); ++i )
	{
		UNetConnection* Connection = Level->NetDriver->ClientConnections(i);
		if( Connection && Connection->Actor && Connection->Actor->IsA(APlayerPawn::StaticClass()) )
			return Cast<APlayerPawn>(Connection->Actor);
	}
	return NULL;
}

static UBOOL WiiNetTestConsoleHasChat( UEngine* Engine )
{
	if( !Engine || !Engine->Client || !Engine->Client->Viewports.Num() ) return 0;
	UConsole* Console = Engine->Client->Viewports(0)->Console;
	UProperty* Messages = WiiNetTestProperty( Console, TEXT("MsgText") );
	if( !Messages || !Console ) return 0;
	for( INT i=0; i<Messages->ArrayDim; ++i )
	{
		FString* Text = (FString*)((BYTE*)Console+Messages->Offset+i*Messages->ElementSize);
		if( appStrstr(**Text,TEXT("UTW_NET_CHAT")) ) return 1;
	}
	return 0;
}

static void WiiNetTestSetInput( UBOOL Active )
{
	appMemzero( &GNetTestRawPads, sizeof(GNetTestRawPads) );
	if( Active )
	{
		GNetTestRawPads.PAD[0].Connected = 1;
		GNetTestRawPads.PAD[0].StickY = 127;
		GNetTestRawPads.PAD[0].TriggerR = 255;
		WiiInputSetTestOverride( &GNetTestRawPads );
	}
	else
		WiiInputSetTestOverride( NULL );
}

static UBOOL WiiNetTestMapIs( ULevel* Level, const TCHAR* Part )
{
	return Level && appStrstr(*Level->URL.Map,Part)!=NULL;
}

static APlayerPawn* WiiNetTestLocalPawn( UEngine* Engine )
{
	return Engine && Engine->Client && Engine->Client->Viewports.Num() ? Engine->Client->Viewports(0)->Actor : NULL;
}

static UBOOL WiiNetTestStartBrowser( UEngine* Engine )
{
	APlayerPawn* Pawn = WiiNetTestLocalPawn( Engine );
	if( !Pawn || !Engine->Client->Viewports(0)->Console ) return 0;
	INT Args[2] = {1,2};
	return WiiNetTestCall(Engine->Client->Viewports(0)->Console,TEXT("MenuCmd"),NULL,NULL,Args,2)!=INDEX_NONE;
}

static void WiiNetTestDumpBrowser()
{
	for( TObjectIterator<UObject> It; It; ++It )
	{
		FString Path = It->GetClass()->GetPathName();
		if( !appStrstr(*Path,TEXT("UBrowserServerList")) && !appStrstr(*Path,TEXT("UTBrowserServerList")) && !appStrstr(*Path,TEXT("UBrowserLocal")) && !appStrstr(*Path,TEXT("ServerPing")) )
			continue;
		printf( "UTW_NET browser %s %s factory '%s' state %d ip '%s' host '%s' map '%s' players %d query %d game %d\n", *Path, It->GetName(),
			*WiiNetTestStringProperty(*It,TEXT("ListFactories")), WiiNetTestIntProperty(*It,TEXT("Socket"),-9),
			*WiiNetTestStringProperty(*It,TEXT("IP")), *WiiNetTestStringProperty(*It,TEXT("HostName")), *WiiNetTestStringProperty(*It,TEXT("MapName")),
			WiiNetTestIntProperty(*It,TEXT("NumPlayers")), WiiNetTestIntProperty(*It,TEXT("QueryPort")), WiiNetTestIntProperty(*It,TEXT("GamePort")) );
	}
}

static UBOOL WiiNetTestJoinFromBrowser()
{
	UClass* ServerClass = WiiNetTestLoadClass( TEXT("UBrowser.UBrowserServerList") );
	UClass* GridClass = WiiNetTestLoadClass( TEXT("UBrowser.UBrowserServerGrid") );
	if( !ServerClass || !GridClass ) return 0;
	UObject* Target = NULL;
	for( TObjectIterator<UObject> It; It; ++It )
	{
		UObject* Server = *It;
		if( !Server->IsA(ServerClass) || Server->GetClass()->GetDefaultObject()==Server ) continue;
		FString Host = WiiNetTestStringProperty( Server, TEXT("HostName") );
		FString Map = WiiNetTestStringProperty( Server, TEXT("MapName") );
		INT Players = WiiNetTestIntProperty( Server, TEXT("NumPlayers") );
		INT Port = WiiNetTestIntProperty( Server, TEXT("GamePort") );
		if( Host.Len() && appStrstr(*Map,TEXT("Deck16")) && Players>0 && Port>0 )
		{
			Target = Server;
			break;
		}
	}
	if( !Target ) return 0;
	// Each page has its own grid, the LAN grid is the one that lists the server.
	for( TObjectIterator<UObject> GridIt; GridIt; ++GridIt )
	for( INT Row=0; Row<32; ++Row )
	{
		UObject* Grid = *GridIt;
		if( !Grid->IsA(GridClass) || Grid->GetClass()->GetDefaultObject()==Grid ) break;
		INT RowArg[1] = {Row};
		UObject* ServerAtRow = NULL;
		if( WiiNetTestCall(Grid,TEXT("GetServerUnderRow"),NULL,NULL,RowArg,1,NULL,NULL,&ServerAtRow)==INDEX_NONE ) return 0;
		if( ServerAtRow==Target )
		{
			WiiNetTestCall( Grid, TEXT("SelectRow"), NULL, NULL, RowArg, 1 );
			WiiNetTestCall( Grid, TEXT("DoubleClickRow"), NULL, NULL, RowArg, 1 );
			return 1;
		}
		if( !ServerAtRow ) break;
	}
	return 0;
}

static void WiiNetTestBeginClientPlay( UBOOL BrowserPhase )
{
	GNetTestClientPawn = WiiNetTestLocalPawn( GNetTestEngine );
	if( !GNetTestClientPawn )
	{
		WiiNetTestFail( TEXT("client pawn missing") );
		return;
	}
	if( !GNetTestClientPawn->PlayerReplicationInfo || !GNetTestClientPawn->PlayerReplicationInfo->PlayerName.Len() )
	{
		// The pawn's PRI reference can replicate a few ticks after the PRI actors themselves.
		if( appSeconds()-GNetTestPhaseStart<=90.0 )
			return;
		WiiNetTestFail( TEXT("client pawn is not possessed") );
		return;
	}
	if( WiiNetTestPlayerCount(GNetTestLevel)<4 )
	{
		WiiNetTestFail( TEXT("PRI list did not contain host, bots, and client") );
		return;
	}
	GNetTestClientLast = GNetTestClientPawn->Location;
	GNetTestClientPath = 0.f;
	GNetTestBotPawn = WiiNetTestFindBot( GNetTestLevel );
	GNetTestBotMoved = 0;
	GNetTestBotPath = 0.f;
	if( GNetTestBotPawn ) GNetTestBotStart = GNetTestBotPawn->Location;
	GNetTestClientMoved = GNetTestClientFired = GNetTestScoreSeen = 0;
	GNetTestChatSent = 0;
	GNetTestTravelSeen = 0;
	WiiNetTestSetInput( 1 );
	GNetTestPhase = BrowserPhase ? NET_CLIENT_PLAY_B : NET_CLIENT_PLAY_A;
	GNetTestPhaseStart = appSeconds();
}

static UBOOL WiiNetTestClientChecks()
{
	GNetTestLevel = GNetTestEngine->GLevel;
	if( !GNetTestLevel || GNetTestLevel->GetLevelInfo()->NetMode!=NM_Client ) return 0;
	APlayerPawn* Pawn = WiiNetTestLocalPawn( GNetTestEngine );
	if( !Pawn ) return 0;
	WiiNetTestSendPosition( Pawn );
	GNetTestClientPath += Min( (Pawn->Location-GNetTestClientLast).Size(), 50.f );
	GNetTestClientLast = Pawn->Location;
	if( GNetTestClientPath>1000.f ) GNetTestClientMoved = 1;
	if( Pawn->bFire || Pawn->bAltFire ) GNetTestClientFired = 1;
	if( !GNetTestBotPawn || GNetTestBotPawn->bDeleteMe )
	{
		GNetTestBotPawn = WiiNetTestFindBot( GNetTestLevel );
		if( GNetTestBotPawn ) GNetTestBotStart = GNetTestBotPawn->Location;
	}
	if( GNetTestBotPawn )
	{
		// A bot leaves the relevant set often, so its path adds up over several sightings.
		GNetTestBotPath += (GNetTestBotPawn->Location-GNetTestBotStart).Size();
		GNetTestBotStart = GNetTestBotPawn->Location;
		if( GNetTestBotPath>100.f ) GNetTestBotMoved = 1;
	}
	// New directions bring the player past walls and into sight of the bots.
	INT Step = (INT)((appSeconds()-GNetTestPhaseStart)/4.0)&3;
	// A dead player respawns on a new press, so the trigger must not stay down.
	GNetTestRawPads.PAD[0].TriggerR = ((INT)(appSeconds()*2.0)&1) ? 255 : 0;
	GNetTestRawPads.PAD[0].StickY = Step==2 ? -127 : 127;
	GNetTestRawPads.PAD[0].StickX = Step==1 ? 127 : Step==3 ? -127 : 0;
	for( INT i=0; i<GNetTestLevel->Actors.Num(); ++i )
	{
		APlayerReplicationInfo* PRI = Cast<APlayerReplicationInfo>( GNetTestLevel->Actors(i) );
		if( PRI && !PRI->bDeleteMe && PRI->Score!=0.f ) GNetTestScoreSeen = 1;
	}
	return 1;
}

void WiiNetTestInit( UEngine* Engine )
{
	if( GNetTestInitialized ) return;
	GNetTestInitialized = 1;
	GNetTestEngine = Cast<UGameEngine>( Engine );
	GNetTestIsHost = strcasecmp(GNetTestRole,"host")==0;
	if( !GNetTestEngine || (!GNetTestIsHost && strcasecmp(GNetTestRole,"client")!=0) )
	{
		WiiNetTestFail( TEXT("[UT99Wii.NetTest] Role must be host or client") );
		return;
	}
	GNetTestLevel = GNetTestEngine->GLevel;
	APlayerPawn* LocalPawn = WiiNetTestLocalPawn( Engine );
	if( LocalPawn ) LocalPawn->bReadyToPlay = 1;
	if( GNetTestIsHost && !WiiNetTestBitStreams() )
	{
		WiiNetTestFail( TEXT("known little-endian bitstream bytes did not match") );
		return;
	}
	if( !WiiNetTestRawSockets() )
	{
		WiiNetTestFail( TEXT("raw nonblocking UDP or TCP socket self test failed") );
		return;
	}
	in_addr HostIP;
	if( GNetTestIsHost )
		HostIP = WiiSocketGetHostIP();
	else if( !inet_aton(GNetTestHostIP,&HostIP) )
		HostIP = WiiSocketGetHostIP();
	if( !inet_aton(GNetTestHostIP,&GNetTestPositionTarget.sin_addr) && !GNetTestIsHost )
	{
		WiiNetTestFail( TEXT("invalid HostIP") );
		return;
	}
	if( !GNetTestIsHost )
		HostIP = GNetTestPositionTarget.sin_addr;
	if( !WiiNetTestStartPositionSocket(GNetTestIsHost,HostIP) )
	{
		WiiNetTestFail( TEXT("position comparison socket setup failed") );
		return;
	}
	if( !WiiNetTestResolve(appFromAnsi(GNetTestHostName),1,&HostIP) )
	{
		WiiNetTestFail( TEXT("AInternetLink.Resolve did not resolve HostName") );
		return;
	}
	if( !WiiNetTestResolve(TEXT("utw-net-test-name.invalid"),0,NULL) )
	{
		WiiNetTestFail( TEXT("AInternetLink.Resolve did not report ResolveFailed with useful text") );
		return;
	}
	if( !WiiNetTestStartActorLinks() )
	{
		WiiNetTestFail( TEXT("AUdpLink or ATcpLink actor setup failed") );
		return;
	}
	GNetTestPhase = GNetTestIsHost ? NET_HOST_WAIT_READY : NET_CLIENT_WAIT_LINKS;
	GNetTestPhaseStart = appSeconds();
}

UBOOL WiiNetTestTick( UEngine* Engine )
{
	if( GNetTestDone ) return 1;
	if( !GNetTestInitialized )
	{
		WiiNetTestFail( TEXT("network test did not initialize") );
		return 1;
	}
	if( !GNetTestLinksPassed )
	{
		if( !WiiNetTestActorLinksTick() )
		{
			WiiNetTestFail( TEXT("AUdpLink or ATcpLink actor send/receive failed") );
			return 1;
		}
		if( !GNetTestLinksPassed ) return 0;
	}
	GNetTestLevel = GNetTestEngine->GLevel;
	static DOUBLE LastDump = 0.0;
	if( appSeconds()-LastDump>15.0 )
	{
		LastDump = appSeconds();
		WiiNetTestDumpPlayers( GNetTestLevel );
		printf( "UTW_NET client path %d bot path %d\n", (INT)GNetTestClientPath, (INT)GNetTestBotPath );
		if( GNetTestPhase==NET_CLIENT_WAIT_BROWSER )
			WiiNetTestDumpBrowser();
	}
	if( GNetTestIsHost )
	{
		INT Connections = GNetTestLevel && GNetTestLevel->NetDriver ? GNetTestLevel->NetDriver->ClientConnections.Num() : 0;
		APlayerPawn* Remote = WiiNetTestFindRemotePawn( GNetTestLevel );
		if( Remote )
		{
			if( !GNetTestRemotePawn || GNetTestRemotePawn!=Remote )
			{
				GNetTestRemotePawn = Remote;
				GNetTestRemoteStart = Remote->Location;
			}
			FVector Delta = Remote->Location-GNetTestRemoteStart;
			if( Delta.X*Delta.X+Delta.Y*Delta.Y+Delta.Z*Delta.Z>10000.f ) GNetTestRemoteMoved = 1;
			if( Remote->bFire || Remote->bAltFire ) GNetTestRemoteFired = 1;
			WiiNetTestCheckPosition( Remote );
			if( WiiNetTestConsoleHasChat(Engine) ) GNetTestRemoteChatted = 1;
		}
		switch( GNetTestPhase )
		{
		case NET_HOST_WAIT_READY:
			if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_ListenServer && GNetTestLevel->NetDriver )
			{
				printf( "HOST READY\n" );
				GNetTestPhase = NET_HOST_WAIT_A;
				GNetTestPhaseStart = appSeconds();
			}
			else if( appSeconds()-GNetTestPhaseStart>60.0 ) WiiNetTestFail( TEXT("listen server did not start") );
			break;
		case NET_HOST_WAIT_A:
			if( Remote )
			{
				GNetTestFirstRemote = Remote;
				GNetTestPhase = NET_HOST_OBSERVE_A;
				GNetTestPhaseStart = appSeconds();
			}
			else if( appSeconds()-GNetTestPhaseStart>150.0 ) WiiNetTestFail( TEXT("first client did not log in") );
			break;
		case NET_HOST_OBSERVE_A:
			// The old connection can close in the tick that brings the second join.
			if( Connections==0 || (Remote && Remote!=GNetTestFirstRemote) )
			{
				printf( "UTW_NET position hits %d of %d\n", GNetTestPositionHits, GNetTestPositionSamples );
				if( !GNetTestRemoteMoved ) WiiNetTestFail( TEXT("server did not observe the remote pawn move") );
				else if( !GNetTestRemoteFired ) WiiNetTestFail( TEXT("server did not observe remote firing") );
				else if( !GNetTestRemoteChatted ) WiiNetTestFail( TEXT("server console did not receive client chat") );
				else if( GNetTestPositionSamples<40 || GNetTestPositionHits*10<GNetTestPositionSamples*9 ) WiiNetTestFail( TEXT("client and server pawn positions did not agree") );
				else { GNetTestPhase=NET_HOST_WAIT_SECOND; GNetTestPhaseStart=appSeconds(); }
			}
			else if( appSeconds()-GNetTestPhaseStart>150.0 ) WiiNetTestFail( TEXT("first client did not leave") );
			break;
		case NET_HOST_WAIT_SECOND:
			if( Remote )
			{
				GNetTestPhase = NET_HOST_OBSERVE_B;
				GNetTestPhaseStart = appSeconds();
			}
			else if( appSeconds()-GNetTestPhaseStart>120.0 ) WiiNetTestFail( TEXT("second browser join did not log in") );
			break;
		case NET_HOST_OBSERVE_B:
			if( Connections==0 ) WiiNetTestFail( TEXT("second client left before ServerTravel") );
			else if( appSeconds()-GNetTestPhaseStart>30.0 )
			{
				GNetTestPhase = NET_HOST_WAIT_TRAVEL;
				GNetTestPhaseStart = appSeconds();
				GNetTestLevel->GetLevelInfo()->eventServerTravel( FString(TEXT("DM-Turbine")), 0 );
			}
			break;
		case NET_HOST_WAIT_TRAVEL:
			if( WiiNetTestMapIs(GNetTestLevel,TEXT("Turbine")) )
			{
				if( GNetTestLevel->GetLevelInfo()->NetMode!=NM_ListenServer ) WiiNetTestFail( TEXT("ServerTravel lost listen-server mode") );
				else { GNetTestPhase=NET_HOST_WAIT_REJOIN; GNetTestPhaseStart=appSeconds(); }
			}
			else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("host did not travel to DM-Turbine") );
			break;
		case NET_HOST_WAIT_REJOIN:
			if( Remote )
			{
				GNetTestPhase=NET_HOST_WAIT_FINAL_LEAVE;
				GNetTestPhaseStart=appSeconds();
			}
			else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("client did not follow ServerTravel") );
			break;
		case NET_HOST_WAIT_FINAL_LEAVE:
			if( Connections==0 ) WiiNetTestPass();
			else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("client did not leave the travelled match") );
			break;
		default:
			break;
		}
		return GNetTestDone;
	}

	APlayerPawn* LocalPawn = WiiNetTestLocalPawn( Engine );
	switch( GNetTestPhase )
	{
	case NET_CLIENT_WAIT_LINKS:
	{
		FString Open = FString::Printf( TEXT("open %s"), appFromAnsi(GNetTestHostIP) );
		if( !GNetTestEngine->Exec(*Open) )
		{
			WiiNetTestFail( TEXT("open by HostIP was not accepted") );
			break;
		}
		GNetTestPhase = NET_CLIENT_WAIT_A;
		GNetTestPhaseStart = appSeconds();
		break;
	}
	case NET_CLIENT_WAIT_A:
		GNetTestLevel = GNetTestEngine->GLevel;
		if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_Client && LocalPawn )
		{
			if( WiiNetTestPlayerCount(GNetTestLevel)>=4 ) WiiNetTestBeginClientPlay( 0 );
			else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("PRI list did not contain host, bots, and client") );
		}
		else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("client did not join by IP") );
		break;
	case NET_CLIENT_PLAY_A:
		WiiNetTestClientChecks();
		if( !GNetTestChatSent && appSeconds()-GNetTestPhaseStart>5.0 )
		{
			GNetTestEngine->Client->Viewports(0)->Exec( TEXT("say UTW_NET_CHAT"), *GLog );
			GNetTestChatSent = 1;
		}
		if( appSeconds()-GNetTestPhaseStart>60.0 )
		{
			if( !GNetTestClientMoved ) WiiNetTestFail( TEXT("client pawn did not move from Wii input") );
			else if( !GNetTestClientFired ) WiiNetTestFail( TEXT("client did not fire from Wii input") );
			else if( !GNetTestBotMoved ) WiiNetTestFail( TEXT("client did not observe bot movement") );
			else if( !GNetTestScoreSeen ) WiiNetTestFail( TEXT("client did not observe replicated scores") );
			else
			{
				GNetTestEngine->Exec( TEXT("disconnect") );
				WiiNetTestSetInput( 0 );
				GNetTestPhase = NET_CLIENT_WAIT_DISCONNECT_A;
				GNetTestPhaseStart = appSeconds();
			}
		}
		break;
	case NET_CLIENT_WAIT_DISCONNECT_A:
		GNetTestLevel = GNetTestEngine->GLevel;
		if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_Standalone && WiiNetTestMapIs(GNetTestLevel,TEXT("Entry")) )
		{
			if( !WiiNetTestStartBrowser(Engine) ) WiiNetTestFail( TEXT("could not open UBrowser LAN page through UTConsole") );
			else { GNetTestPhase=NET_CLIENT_WAIT_BROWSER; GNetTestPhaseStart=appSeconds(); }
		}
		else if( appSeconds()-GNetTestPhaseStart>45.0 ) WiiNetTestFail( TEXT("client did not return to Entry") );
		break;
	case NET_CLIENT_WAIT_BROWSER:
		if( WiiNetTestJoinFromBrowser() )
		{
			GNetTestPhase=NET_CLIENT_WAIT_B;
			GNetTestPhaseStart=appSeconds();
		}
		else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("UBrowser LAN broadcast or server info did not appear") );
		break;
	case NET_CLIENT_WAIT_B:
		GNetTestLevel = GNetTestEngine->GLevel;
		if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_Client && LocalPawn )
		{
			if( WiiNetTestPlayerCount(GNetTestLevel)<4 )
			{
				if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("browser join PRI list incomplete") );
			}
			else WiiNetTestBeginClientPlay( 1 );
		}
		else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("UBrowser LAN join did not connect") );
		break;
	case NET_CLIENT_PLAY_B:
		GNetTestLevel = GNetTestEngine->GLevel;
		if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_Client && WiiNetTestMapIs(GNetTestLevel,TEXT("Turbine")) )
		{
			if( !GNetTestTravelSeen ) { GNetTestTravelSeen=1; GNetTestPhaseStart=appSeconds(); }
			WiiNetTestClientChecks();
			if( appSeconds()-GNetTestPhaseStart>30.0 )
			{
				GNetTestEngine->Exec( TEXT("disconnect") );
				WiiNetTestSetInput( 0 );
				GNetTestPhase=NET_CLIENT_WAIT_DISCONNECT_B;
				GNetTestPhaseStart=appSeconds();
			}
		}
		else if( appSeconds()-GNetTestPhaseStart>90.0 ) WiiNetTestFail( TEXT("client did not follow ServerTravel to DM-Turbine") );
		break;
	case NET_CLIENT_WAIT_DISCONNECT_B:
		GNetTestLevel = GNetTestEngine->GLevel;
		if( GNetTestLevel && GNetTestLevel->GetLevelInfo()->NetMode==NM_Standalone ) WiiNetTestPass();
		else if( appSeconds()-GNetTestPhaseStart>45.0 ) WiiNetTestFail( TEXT("client did not disconnect after ServerTravel") );
		break;
	default:
		break;
	}
	return GNetTestDone;
}

#endif
