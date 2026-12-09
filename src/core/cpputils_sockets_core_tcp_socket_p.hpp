//
// repo:			cpputils-sockets
// file:            cpputils_sockets_core_tcp_socket_p.hpp
// path:			src/core/cpputils_sockets_core_tcp_socket_p.hpp
// created on:		2023 Jul 01
// created by:		Davit Kalantaryan (davit.kalantaryan@desy.de)
//

#pragma once

#include <cpputils/sockets/tcp_socket.hpp>
#include <cpputils/sockets/socket_data.hpp>
#include <cinternal/bistateflags.h>


namespace cpputils { namespace sockets{


class CPPUTILS_DLL_PRIVATE tcp_socket_p
{
public:
	socket_t	sock;
    int         timeoutMs;
#ifdef _WIN64
    int         reserved01;
#endif
    CPPUTILS_BISTATE_FLAGS_UN(
        isBlocking
    )flags;
};


#ifdef GetSocketAddressInline_needed
static inline int GetSocketAddressInline(socket_t a_sock, sockaddr_in* CPPUTILS_ARG_NN a_sockAddr_p) noexcept{
    cpputils_socklen_t sock_name_addr_len = static_cast<cpputils_socklen_t>(sizeof(struct sockaddr_in));
    const int rtn = ::getsockname(a_sock, (struct sockaddr*)a_sockAddr_p, &sock_name_addr_len);
    if (CHECK_FOR_SOCK_ERROR(rtn)) {
        return rtn;
    }
    return 0;
}
#endif


#ifdef GetPortNumberFromSocketAddressInline_needed
static inline int GetPortNumberFromSocketAddressInline(const sockaddr_in& a_sockAddr) noexcept{
    return ntohs(a_sockAddr.sin_port);
}
#endif


#ifdef MakeSocketNonBlockingInline_needed
static inline void MakeSocketNonBlockingInline(socket_t a_sock) noexcept{
#ifdef	_WIN32
	unsigned long on = 1;
	ioctlsocket(a_sock, FIONBIO, &on);
#else
	int status;
	if ((status = fcntl(a_sock, F_GETFL, 0)) != -1) {
		status |= O_NONBLOCK;
		fcntl(a_sock, F_SETFL, status);
	}
#endif
}
#endif


}}  //  namespace cpputils { namespace sockets{
