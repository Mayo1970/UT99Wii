#include <network.h>
#undef INVALID_SOCKET
#undef SOCKET_ERROR
#include "IpDrvPrivate.h"
#include "WiiSocket.h"
#include <poll.h>
#include <ogc/lwp_watchdog.h>

extern void WiiDrvPump();

static pthread_mutex_t GResolverMutex = PTHREAD_MUTEX_INITIALIZER;
static struct pollsd GSelectPolls[FD_SETSIZE];
static INT GSelectSockets[FD_SETSIZE];
static INT GSelectReadMask[FD_SETSIZE];
static INT GSelectWriteMask[FD_SETSIZE];
static INT GSelectExceptMask[FD_SETSIZE];
static volatile INT GNetState = 0;
static u32 GHostIP = 0;
static volatile UBOOL GNetInitRequested = 0;
static u64 GNetRetryAt = 0;
static INT GNetBusyRetries = 50;
static TCHAR GNetErrorText[128];

static INT NetResult( INT Result )
{
	if( Result < 0 )
	{
		errno = -Result;
		return -1;
	}
	return Result;
}

static INT NetSocketId( INT Socket )
{
	if( Socket <= 0 )
	{
		errno = EBADF;
		return -1;
	}
	return Socket - 1;
}

static void CopySocketAddress( sockaddr* Dest, const sockaddr* Src )
{
	appMemzero( Dest, 32 );
	if( Src )
	{
		appMemcpy( Dest, Src, 8 );
		Dest->sa_len = 8;
	}
}

static void CopySocketAddressOut( sockaddr* Dest, unsigned int* DestLen, const sockaddr* Src )
{
	if( Dest )
	{
		unsigned int CopyLen = DestLen ? Min<unsigned int>( *DestLen, sizeof(sockaddr_in) ) : sizeof(sockaddr_in);
		appMemcpy( Dest, Src, CopyLen );
	}
	if( DestLen )
		*DestLen = sizeof(sockaddr_in);
}

INT WiiSocketSocket( INT Domain, INT Type, INT Protocol )
{
	// IOS accepts only protocol 0 and takes TCP or UDP from the type.
	(void)Protocol;
	INT Result = NetResult( net_socket( Domain, Type, 0 ) );
	if( Result < 0 )
		return -1;
	// ioQuake3-wii sets this on hardware; Dolphin does not know the option, so errors do not count.
	if( Type == SOCK_DGRAM )
	{
		INT One = 1;
		net_setsockopt( Result, SOL_SOCKET, SO_BROADCAST, &One, sizeof(One) );
	}
	return Result + 1;
}

INT WiiSocketBind( INT Socket, const sockaddr* Addr, unsigned int AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	(void)AddrLen;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	CopySocketAddress( &Local.Address, Addr );
	return NetResult( net_bind( Id, &Local.Address, 8 ) );
}

INT WiiSocketListen( INT Socket, INT Backlog )
{
	INT Id = NetSocketId( Socket );
	return Id < 0 ? -1 : NetResult( net_listen( Id, Backlog ) );
}

INT WiiSocketAccept( INT Socket, sockaddr* Addr, unsigned int* AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	appMemzero( Local.Bytes, sizeof(Local.Bytes) );
	u32 Len = 8;
	INT Result = NetResult( net_accept( Id, &Local.Address, &Len ) );
	if( Result >= 0 )
	{
		if( Addr ) CopySocketAddressOut( Addr, AddrLen, &Local.Address );
		Result++;
	}
	return Result;
}

INT WiiSocketConnect( INT Socket, const sockaddr* Addr, unsigned int AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	CopySocketAddress( &Local.Address, Addr );
	INT Result = NetResult( net_connect( Id, &Local.Address, 8 ) );
	if( Result < 0 && errno == EINPROGRESS )
		errno = EAGAIN;
	return Result;
}

INT WiiSocketSend( INT Socket, const char* Data, INT Len, INT Flags )
{
	INT Id = NetSocketId( Socket );
	return Id < 0 ? -1 : NetResult( net_send( Id, Data, Len, Flags ) );
}

INT WiiSocketSendTo( INT Socket, const char* Data, INT Len, INT Flags, const sockaddr* Addr, unsigned int AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	if( Addr ) CopySocketAddress( &Local.Address, Addr );
	return NetResult( net_sendto( Id, Data, Len, Flags, Addr ? &Local.Address : NULL, Addr ? 8 : 0 ) );
}

INT WiiSocketRecv( INT Socket, char* Data, INT Len, INT Flags )
{
	INT Id = NetSocketId( Socket );
	return Id < 0 ? -1 : NetResult( net_recv( Id, Data, Len, Flags ) );
}

INT WiiSocketRecvFrom( INT Socket, char* Data, INT Len, INT Flags, sockaddr* Addr, unsigned int* AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	appMemzero( Local.Bytes, sizeof(Local.Bytes) );
	u32 LenOut = 8;
	INT Result = NetResult( net_recvfrom( Id, Data, Len, Flags, &Local.Address, &LenOut ) );
	if( Result >= 0 && Addr ) CopySocketAddressOut( Addr, AddrLen, &Local.Address );
	return Result;
}

INT WiiSocketSelect( INT Nfds, fd_set* ReadSet, fd_set* WriteSet, fd_set* ExceptSet, timeval* Timeout )
{
	(void)Nfds;
	INT Count = 0;
	if( (ReadSet && FD_ISSET(0,ReadSet)) || (WriteSet && FD_ISSET(0,WriteSet))
	|| (ExceptSet && FD_ISSET(0,ExceptSet)) )
	{
		errno = EBADF;
		return -1;
	}
	for( INT Fd=1; Fd<FD_SETSIZE; ++Fd )
	{
		UBOOL WantRead = ReadSet && FD_ISSET( Fd, ReadSet );
		UBOOL WantWrite = WriteSet && FD_ISSET( Fd, WriteSet );
		if( !WantRead && !WantWrite && !(ExceptSet && FD_ISSET(Fd, ExceptSet)) ) continue;
		if( Fd <= 0 ) { errno = EBADF; return -1; }
		INT Index = -1;
		for( INT i=0; i<Count; ++i ) if( GSelectSockets[i] == Fd ) { Index = i; break; }
		if( Index < 0 )
		{
			if( Count >= FD_SETSIZE ) { errno = EINVAL; return -1; }
			Index = Count++;
			GSelectSockets[Index] = Fd;
			GSelectPolls[Index].socket = Fd - 1;
			GSelectPolls[Index].events = 0;
			GSelectPolls[Index].revents = 0;
			GSelectReadMask[Index] = GSelectWriteMask[Index] = GSelectExceptMask[Index] = 0;
		}
		if( WantRead ) { GSelectPolls[Index].events |= POLLIN; GSelectReadMask[Index] = 1; }
		if( WantWrite ) { GSelectPolls[Index].events |= POLLOUT; GSelectWriteMask[Index] = 1; }
		if( ExceptSet && FD_ISSET(Fd, ExceptSet) ) { GSelectPolls[Index].events |= POLLPRI; GSelectExceptMask[Index] = 1; }
	}
	if( ReadSet ) FD_ZERO( ReadSet );
	if( WriteSet ) FD_ZERO( WriteSet );
	if( ExceptSet ) FD_ZERO( ExceptSet );
	if( Count == 0 ) return 0;
	INT Wait = -1;
	if( Timeout )
	{
		Wait = (INT)(Timeout->tv_sec * 1000 + (Timeout->tv_usec + 999) / 1000);
		if( Wait < 0 ) Wait = 0;
	}
	INT Result = NetResult( net_poll( GSelectPolls, Count, Wait ) );
	if( Result < 0 ) return -1;
	INT Ready = 0;
	for( INT i=0; i<Count; ++i )
	{
		INT Error = GSelectPolls[i].revents & (POLLERR|POLLHUP|POLLNVAL);
		UBOOL IsRead = GSelectReadMask[i] && ((GSelectPolls[i].revents & POLLIN) || Error);
		UBOOL IsWrite = GSelectWriteMask[i] && (GSelectPolls[i].revents & POLLOUT) && !Error;
		UBOOL IsExcept = ExceptSet && GSelectExceptMask[i] && (Error || (GSelectPolls[i].revents & POLLPRI));
		if( IsRead ) FD_SET( GSelectSockets[i], ReadSet );
		if( IsWrite ) FD_SET( GSelectSockets[i], WriteSet );
		if( IsExcept ) FD_SET( GSelectSockets[i], ExceptSet );
		Ready += IsRead + IsWrite + IsExcept;
	}
	return Ready;
}

INT WiiSocketShutdown( INT Socket, INT How )
{
	INT Id = NetSocketId( Socket );
	return Id < 0 ? -1 : NetResult( net_shutdown( Id, How ) );
}

INT WiiSocketClose( INT Socket )
{
	INT Id = NetSocketId( Socket );
	return Id < 0 ? -1 : NetResult( net_close( Id ) );
}

INT WiiSocketIoctl( INT Socket, INT Request, void* Arg )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	if( Request == FIONBIO )
		return NetResult( net_ioctl( Id, FIONBIO, Arg ) );
	errno = EINVAL;
	return -1;
}

INT WiiSocketSetSockOpt( INT Socket, INT Level, INT OptName, const char* OptVal, INT OptLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	(void)Level;
	(void)OptName;
	(void)OptVal;
	(void)OptLen;
	return 0;
}

INT WiiSocketGetSockOpt( INT Socket, INT Level, INT OptName, char* OptVal, unsigned int* OptLen )
{
	if( NetSocketId( Socket ) < 0 ) return -1;
	(void)Level;
	(void)OptName;
	(void)OptVal;
	(void)OptLen;
	errno = ENOPROTOOPT;
	return -1;
}

INT WiiSocketGetSockName( INT Socket, sockaddr* Addr, unsigned int* AddrLen )
{
	INT Id = NetSocketId( Socket );
	if( Id < 0 ) return -1;
	union { u8 Bytes[32] __attribute__((aligned(32))); sockaddr Address; } Local;
	appMemzero( Local.Bytes, sizeof(Local.Bytes) );
	u32 Len = 8;
	INT Result = NetResult( net_getsockname( Id, &Local.Address, &Len ) );
	if( Result == 0 ) CopySocketAddressOut( Addr, AddrLen, &Local.Address );
	return Result;
}

in_addr WiiSocketGetHostByName( const char* Name )
{
	in_addr Result;
	Result.s_addr = 0;
	if( inet_aton( Name, &Result ) )
		return Result;
	pthread_mutex_lock( &GResolverMutex );
	struct hostent* Host = net_gethostbyname( Name );
	if( Host && Host->h_addrtype == AF_INET && Host->h_length >= (INT)sizeof(Result) && Host->h_addr_list && Host->h_addr_list[0] )
		appMemcpy( &Result, Host->h_addr_list[0], sizeof(Result) );
	else
	{
		INT Error = errno;
		if( Error < 0 ) Error = -Error;
		errno = Error ? Error : HOST_NOT_FOUND;
	}
	pthread_mutex_unlock( &GResolverMutex );
	return Result;
}

in_addr WiiSocketGetHostIP()
{
	// Cached once non-zero; a bind per link would otherwise ask IOS every time.
	if( !GHostIP )
		GHostIP = net_gethostip();
	in_addr Result;
	Result.s_addr = GHostIP;
	return Result;
}

static s32 NetInitCallback( s32 Result, void* UserData )
{
	(void)Result;
	(void)UserData;
	return Result;
}

static void SetNetworkState( INT State, const TCHAR* Message )
{
	if( GNetState != State )
	{
		GNetState = State;
		debugf( NAME_Init, TEXT("%s"), Message );
	}
}

static void StartNetworkAttempt()
{
	if( GNetInitRequested || gettime() < GNetRetryAt )
		return;
	GNetInitRequested = 1;
	INT Result = net_init_async( NetInitCallback, NULL );
	if( Result == 0 || Result == -EBUSY )
	{
		return;
	}
	GNetInitRequested = 0;
	GNetRetryAt = gettime() + secs_to_ticks(5);
	appSprintf( GNetErrorText, TEXT("libogc network initialization failed (%i)"), Result );
	SetNetworkState( 2, GNetErrorText );
}

void WiiSocketStartNet()
{
	StartNetworkAttempt();
}

void WiiSocketPollNet()
{
	if( !GNetInitRequested )
	{
		if( GNetState == 4 )
			StartNetworkAttempt();
		return;
	}
	INT Status = net_get_status();
	if( Status == -EBUSY )
		return;
	GNetInitRequested = 0;
	// IOS can answer EAGAIN or 24 for some seconds after boot (seen with ioQuake3-wii).
	if( (Status == -EAGAIN || Status == -24) && GNetBusyRetries > 0 )
	{
		GNetBusyRetries--;
		GNetRetryAt = gettime() + millisecs_to_ticks(100);
		GNetState = 4;
		return;
	}
	if( Status != 0 )
	{
		GNetRetryAt = gettime() + secs_to_ticks(5);
		appSprintf( GNetErrorText, TEXT("libogc network initialization failed (%i)"), Status );
		SetNetworkState( 2, GNetErrorText );
		return;
	}
	if( net_gethostip() )
	{
		GNetRetryAt = 0;
		*GNetErrorText = 0;
		SetNetworkState( 1, TEXT("libogc network ready") );
		return;
	}
	net_deinit();
	GNetRetryAt = gettime() + secs_to_ticks(5);
	appSprintf( GNetErrorText, TEXT("libogc network has no assigned IPv4 address") );
	SetNetworkState( 2, GNetErrorText );
}

UBOOL WiiSocketEnsureNetwork( FString& Error, UBOOL bWait )
{
	u64 Start = gettime();
	for( ;; )
	{
		if( GNetState == 1 )
		{
			if( net_gethostip() )
			{
				Error = TEXT("");
				return 1;
			}
			GNetRetryAt = gettime() + secs_to_ticks(5);
			appSprintf( GNetErrorText, TEXT("libogc network has no assigned IPv4 address") );
			SetNetworkState( 2, GNetErrorText );
		}
		WiiSocketPollNet();
		if( GNetState == 1 && net_gethostip() )
		{
			Error = TEXT("");
			return 1;
		}
		if( !GNetInitRequested )
		{
			StartNetworkAttempt();
			if( !GNetInitRequested && GNetState != 4 )
			{
				Error = *GNetErrorText ? GNetErrorText : TEXT("libogc network is unavailable");
				return 0;
			}
		}
		if( !bWait )
		{
			Error = TEXT("libogc network initialization is still running");
			return 0;
		}
		if( gettime() - Start >= secs_to_ticks(10) )
		{
			Error = TEXT("libogc network initialization timed out");
			SetNetworkState( 2, *Error );
			return 0;
		}
		WiiDrvPump();
		if( GIsRequestingExit )
		{
			Error = TEXT("libogc network initialization interrupted by exit");
			return 0;
		}
		usleep( 10000 );
	}
}

void WiiSocketShutdownNet()
{
	net_deinit();
	net_wc24cleanup();
	GHostIP = 0;
	GNetInitRequested = 0;
	GNetState = 0;
}
