#ifdef PLATFORM_WII

INT WiiSocketSocket( INT Domain, INT Type, INT Protocol );
INT WiiSocketBind( INT Socket, const sockaddr* Addr, unsigned int AddrLen );
INT WiiSocketListen( INT Socket, INT Backlog );
INT WiiSocketAccept( INT Socket, sockaddr* Addr, unsigned int* AddrLen );
INT WiiSocketConnect( INT Socket, const sockaddr* Addr, unsigned int AddrLen );
INT WiiSocketSend( INT Socket, const char* Data, INT Len, INT Flags );
INT WiiSocketSendTo( INT Socket, const char* Data, INT Len, INT Flags, const sockaddr* Addr, unsigned int AddrLen );
INT WiiSocketRecv( INT Socket, char* Data, INT Len, INT Flags );
INT WiiSocketRecvFrom( INT Socket, char* Data, INT Len, INT Flags, sockaddr* Addr, unsigned int* AddrLen );
INT WiiSocketSelect( INT Nfds, fd_set* ReadSet, fd_set* WriteSet, fd_set* ExceptSet, timeval* Timeout );
INT WiiSocketShutdown( INT Socket, INT How );
INT WiiSocketClose( INT Socket );
INT WiiSocketIoctl( INT Socket, INT Request, void* Arg );
INT WiiSocketSetSockOpt( INT Socket, INT Level, INT OptName, const char* OptVal, INT OptLen );
INT WiiSocketGetSockOpt( INT Socket, INT Level, INT OptName, char* OptVal, unsigned int* OptLen );
INT WiiSocketGetSockName( INT Socket, sockaddr* Addr, unsigned int* AddrLen );
in_addr WiiSocketGetHostByName( const char* Name );
in_addr WiiSocketGetHostIP();
void WiiSocketStartNet();
void WiiSocketPollNet();
void WiiSocketShutdownNet();
UBOOL WiiSocketEnsureNetwork( FString& Error, UBOOL bWait );

#define socket(domain,type,protocol) WiiSocketSocket((domain),(type),(protocol))
#define bind(socket,addr,len) WiiSocketBind((socket),(addr),(unsigned int)(len))
#define listen(socket,backlog) WiiSocketListen((socket),(backlog))
#define accept(socket,addr,len) WiiSocketAccept((socket),(addr),(unsigned int*)(len))
#define connect(socket,addr,len) WiiSocketConnect((socket),(addr),(unsigned int)(len))
#define send(socket,data,len,flags) WiiSocketSend((socket),(data),(len),(flags))
#define sendto(socket,data,len,flags,addr,addrlen) WiiSocketSendTo((socket),(data),(len),(flags),(addr),(unsigned int)(addrlen))
#define recv(socket,data,len,flags) WiiSocketRecv((socket),(data),(len),(flags))
#define recvfrom(socket,data,len,flags,addr,addrlen) WiiSocketRecvFrom((socket),(data),(len),(flags),(addr),(unsigned int*)(addrlen))
#define select(nfds,readset,writeset,exceptset,timeout) WiiSocketSelect((nfds),(readset),(writeset),(exceptset),(timeout))
#define shutdown(socket,how) WiiSocketShutdown((socket),(how))
#define closesocket(socket) WiiSocketClose((socket))
#define ioctlsocket(socket,request,arg) WiiSocketIoctl((socket),(request),(arg))
#define setsockopt(socket,level,optname,optval,optlen) WiiSocketSetSockOpt((socket),(level),(optname),(const char*)(optval),(optlen))
#define getsockopt(socket,level,optname,optval,optlen) WiiSocketGetSockOpt((socket),(level),(optname),(char*)(optval),(unsigned int*)(optlen))
#define getsockname(socket,addr,addrlen) WiiSocketGetSockName((socket),(addr),(unsigned int*)(addrlen))
#define gethostbyname(name) WiiSocketGetHostByName((name))

#endif
