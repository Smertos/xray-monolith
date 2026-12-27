#ifndef XW_WINSOCK2_H
#define XW_WINSOCK2_H
#include <windows.h>
#include <errno.h>
#include <sys/time.h>
typedef UINT_PTR SOCKET; typedef int socklen_t; typedef unsigned short u_short; typedef unsigned long u_long; typedef unsigned int u_int; typedef unsigned char u_char;
#define INVALID_SOCKET ((SOCKET)~(SOCKET)0)
#define SOCKET_ERROR (-1)
#define FD_SETSIZE 64
typedef struct fd_set { u_int fd_count; SOCKET fd_array[FD_SETSIZE]; } fd_set;
struct xw_wstimeval { long tv_sec, tv_usec; };
struct in_addr { union { struct { u_char s_b1, s_b2, s_b3, s_b4; } S_un_b; u_long S_addr; } S_un; };
#define s_addr S_un.S_addr
struct in6_addr { union { u_char Byte[16]; u_short Word[8]; } u; };
struct sockaddr { u_short sa_family; char sa_data[14]; };
struct sockaddr_in { short sin_family; u_short sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct sockaddr_in6 { short sin6_family; u_short sin6_port; u_long sin6_flowinfo; struct in6_addr sin6_addr; u_long sin6_scope_id; };
struct sockaddr_storage { short ss_family; char pad1[6]; long long align; char pad2[112]; };
typedef struct sockaddr_storage SOCKADDR_STORAGE;
#define h_addr h_addr_list[0]
#define IN6ADDR_ANY_INIT {{{0}}}
struct linger { u_short l_onoff, l_linger; }; struct ip_mreq { struct in_addr imr_multiaddr, imr_interface; }; struct ipv6_mreq { struct in6_addr ipv6mr_multiaddr; ULONG ipv6mr_interface; };
struct hostent { char* h_name; char** h_aliases; short h_addrtype, h_length; char** h_addr_list; };
struct addrinfo { int ai_flags, ai_family, ai_socktype, ai_protocol; size_t ai_addrlen; char* ai_canonname; struct sockaddr* ai_addr; struct addrinfo* ai_next; };
typedef struct { WORD wVersion, wHighVersion; unsigned short iMaxSockets, iMaxUdpDg; char* lpVendorInfo; char szDescription[257], szSystemStatus[129]; } WSADATA, *LPWSADATA;
#define MAKEWORD(a, b) ((WORD)((BYTE)(a) | (WORD)(BYTE)(b) << 8))
#define LOBYTE(w) ((BYTE)(w))
#define HIBYTE(w) ((BYTE)((w) >> 8))
#define FD_ZERO(s) ((void)((s)->fd_count = 0))
#define FD_ISSET(f, s) __WSAFDIsSet((SOCKET)(f), (s))
#define FD_SET(f, s) do { fd_set* s_ = (s); if (!FD_ISSET(f, s_) && s_->fd_count < FD_SETSIZE) s_->fd_array[s_->fd_count++] = (f); } while (0)
#define FD_CLR(f, s) do { fd_set* s_ = (s); for (u_int i_ = 0; i_ < s_->fd_count; ++i_) if (s_->fd_array[i_] == (f)) { s_->fd_array[i_] = s_->fd_array[--s_->fd_count]; break; } } while (0)
enum { AF_UNSPEC = 0, AF_INET = 2, AF_INET6 = 23, SOCK_STREAM = 1, SOCK_DGRAM = 2, SOCK_RAW = 3, IPPROTO_IP = 0, IPPROTO_TCP = 6, IPPROTO_UDP = 17, IPPROTO_IPV6 = 41 };
#define SOL_SOCKET 0xffff
#define SO_REUSEADDR 0x4
#define SO_KEEPALIVE 0x8
#define SO_DONTROUTE 0x10
#define SO_BROADCAST 0x20
#define SO_LINGER 0x80
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_ERROR 0x1007
#define TCP_NODELAY 1
#define IP_MULTICAST_IF 9
#define IP_MULTICAST_TTL 10
#define IP_MULTICAST_LOOP 11
#define IP_ADD_MEMBERSHIP 12
#define IP_DROP_MEMBERSHIP 13
#define IPV6_UNICAST_HOPS 4
#define IPV6_MULTICAST_IF 9
#define IPV6_MULTICAST_HOPS 10
#define IPV6_MULTICAST_LOOP 11
#define IPV6_ADD_MEMBERSHIP 12
#define IPV6_DROP_MEMBERSHIP 13
#define IPV6_V6ONLY 27
#define INADDR_ANY 0ul
#define INADDR_NONE 0xfffffffful
#define INET_ADDRSTRLEN 22
#define INET6_ADDRSTRLEN 65
#define SOMAXCONN 0x7fffffff
#define FIONBIO ((long)0x8004667E)
#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2
#define AI_PASSIVE 1
#define AI_NUMERICHOST 4
#define AI_NUMERICSERV 8
#define NI_NUMERICHOST 2
#define NI_NUMERICSERV 8
#define NI_MAXHOST 1025
#define NI_MAXSERV 32
#define EAI_AGAIN 11002
#define EAI_BADFLAGS 10022
#define EAI_FAIL 11003
#define EAI_FAMILY 10047
#define EAI_MEMORY 8
#define EAI_NONAME 11001
#define EAI_SERVICE 10109
#define EAI_SOCKTYPE 10044
#define WSAEINTR 10004
#define WSAEACCES 10013
#define WSAEFAULT 10014
#define WSAEINVAL 10022
#define WSAEMFILE 10024
#define WSAEWOULDBLOCK 10035
#define WSAEINPROGRESS 10036
#define WSAEALREADY 10037
#define WSAENOTSOCK 10038
#define WSAEDESTADDRREQ 10039
#define WSAEMSGSIZE 10040
#define WSAEPROTOTYPE 10041
#define WSAENOPROTOOPT 10042
#define WSAEPROTONOSUPPORT 10043
#define WSAESOCKTNOSUPPORT 10044
#define WSAEOPNOTSUPP 10045
#define WSAEPFNOSUPPORT 10046
#define WSAEAFNOSUPPORT 10047
#define WSAEADDRINUSE 10048
#define WSAEADDRNOTAVAIL 10049
#define WSAENETDOWN 10050
#define WSAENETUNREACH 10051
#define WSAENETRESET 10052
#define WSAECONNABORTED 10053
#define WSAECONNRESET 10054
#define WSAENOBUFS 10055
#define WSAEISCONN 10056
#define WSAENOTCONN 10057
#define WSAESHUTDOWN 10058
#define WSAETIMEDOUT 10060
#define WSAECONNREFUSED 10061
#define WSAEHOSTDOWN 10064
#define WSAEHOSTUNREACH 10065
#define WSAEPROCLIM 10067
#define WSASYSNOTREADY 10091
#define WSAVERNOTSUPPORTED 10092
#define WSANOTINITIALISED 10093
#define WSAEDISCON 10101
#define WSAHOST_NOT_FOUND 11001
#define WSATRY_AGAIN 11002
#define WSANO_RECOVERY 11003
#define WSANO_DATA 11004
XW_BEGIN
int WSAStartup(WORD, LPWSADATA); int WSACleanup(void); int WSAGetLastError(void); void WSASetLastError(int); int __WSAFDIsSet(SOCKET, fd_set*);
SOCKET socket(int, int, int); int closesocket(SOCKET); int bind(SOCKET, const struct sockaddr*, int); int listen(SOCKET, int); SOCKET accept(SOCKET, struct sockaddr*, int*); int connect(SOCKET, const struct sockaddr*, int); int shutdown(SOCKET, int);
int send(SOCKET, const char*, int, int); int recv(SOCKET, char*, int, int); int sendto(SOCKET, const char*, int, int, const struct sockaddr*, int); int recvfrom(SOCKET, char*, int, int, struct sockaddr*, int*);
int xw_ws_select(int, fd_set*, fd_set*, fd_set*, const struct xw_wstimeval*) __asm__("select"); /* Winsock timeval has 32-bit fields */
XW_INLINE int select(int n, fd_set* r, fd_set* w, fd_set* e, const struct timeval* t) { struct xw_wstimeval v; if (t) { v.tv_sec = (long)t->tv_sec; v.tv_usec = t->tv_usec; } return xw_ws_select(n, r, w, e, t ? &v : 0); }
int ioctlsocket(SOCKET, long, u_long*); int getsockopt(SOCKET, int, int, char*, int*); int setsockopt(SOCKET, int, int, const char*, int); int getsockname(SOCKET, struct sockaddr*, int*); int getpeername(SOCKET, struct sockaddr*, int*);
struct hostent* gethostbyname(const char*); struct hostent* gethostbyaddr(const char*, int, int); int gethostname(char*, int); char* inet_ntoa(struct in_addr); u_long inet_addr(const char*); u_short htons(u_short); u_short ntohs(u_short); u_long htonl(u_long); u_long ntohl(u_long);
int getaddrinfo(const char*, const char*, const struct addrinfo*, struct addrinfo**); void freeaddrinfo(struct addrinfo*); int getnameinfo(const struct sockaddr*, int, char*, DWORD, char*, DWORD, int); const char* inet_ntop(int, const void*, char*, size_t); int inet_pton(int, const char*, void*);
XW_INLINE const char* gai_strerrorA(int e) { static char b[32]; (void)e; b[0] = 0; return b; }
XW_END
#define gai_strerror gai_strerrorA
#endif
