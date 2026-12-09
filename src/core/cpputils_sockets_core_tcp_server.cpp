//
// repo:			cpputils-sockets
// file:            cpputils_sockets_core_tcp_server.cpp
// path:			src/core/cpputils_sockets_core_tcp_server.cpp
// created on:		2023 Jul 01
// created by:		Davit Kalantaryan (davit.kalantaryan@desy.de)
//


#include <cpputils/sockets/internal_header.h>

#ifndef cinternal_gettid_needed
#define cinternal_gettid_needed
#endif
#ifndef cinternal_unnamed_sema_wait_ms_needed
#define cinternal_unnamed_sema_wait_ms_needed
#endif
#ifndef MakeSocketNonBlockingInline_needed
#define MakeSocketNonBlockingInline_needed
#endif
#ifndef GetPortNumberFromSocketAddressInline_needed
#define GetPortNumberFromSocketAddressInline_needed
#endif
#ifndef GetSocketAddressInline_needed
#define GetSocketAddressInline_needed
#endif

#include <cpputils/sockets/tcp_server.hpp>
#include "cpputils_sockets_core_tcp_socket_p.hpp"
#include <cinternal/unnamed_semaphore.h>
#include <cinternal/bistateflags.h>
#include <cinternal/signals.h>
#include <cinternal/gettid.h>
#include <cinternal/disable_compiler_warnings.h>
#include <thread>
#ifdef CPPSOCKETS_TCP_SERVER_EXTRA_LOGGING_NEEDED
#include <inttypes.h>
#endif
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#ifdef CPPSOCKETS_TCP_SERVER_USE_CINTERNAL_LOGGER
#include <cinternal/logger.h>
#else
#include <stdio.h>
#include <stdarg.h>
#endif
#include <qtutils/core/logger.hpp>
#include <cinternal/undisable_compiler_warnings.h>


namespace cpputils { namespace sockets{


#define CPPUTILS_SOCKS_INTERNAL_STP_SRV         "__stopServer"
#define CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN     sizeof(CPPUTILS_SOCKS_INTERNAL_STP_SRV)

#define cpputilsAsynSrvDt(_data)                static_cast<tcp_server_async_p*>(_data)

#define CPPSOCKETS_ADDR_BUFF_SIZE               4096
static_assert(CPPSOCKETS_ADDR_BUFF_SIZE>sizeof(sockaddr_in),"Buffer shall b e enough large to contain sockaddr_in data");
static_assert(CPPSOCKETS_ADDR_BUFF_SIZE>sizeof(sockaddr_in6),"Buffer shall b e enough large to contain sockaddr_in6 data");


#ifdef _MSC_VER
#pragma warning (disable:5039)
#pragma warning (disable:4820)
#endif


#ifndef CppSocketsTcpSrvLoggerCritical
#ifdef CPPSOCKETS_TCP_SERVER_USE_CINTERNAL_LOGGER

#define CppSocketsTcpSrvLoggerCritical                      CInternalLogCritical
#define CppSocketsTcpSrvLoggerDebugLogLvl                   CInternalLogDebugLogLvl

#else  //  #ifdef CPPSOCKETS_TCP_SERVER_USE_CINTERNAL_LOGGER


static int s_nLogLevel = 0;

static inline void CppSocketsTcpSrvLoggerDbgLogLvlInlineRaw(int a_logLevel, FILE* CPPUTILS_ARG_NN a_pOut, const char* CPPUTILS_ARG_NN a_frmt, ...) noexcept{
    if(a_logLevel<=s_nLogLevel){
        va_list argptr;
        va_start(argptr,a_frmt);
        vfprintf(a_pOut,a_frmt,argptr);
        va_end(argptr);
        fprintf(a_pOut,"\n");
        fflush(a_pOut);
    }
}

#define CppSocketsTcpSrvLoggerCritical(...)                 CppSocketsTcpSrvLoggerDbgLogLvlInlineRaw(0,stderr,__VA_ARGS__)
#define CppSocketsTcpSrvLoggerDebugLogLvl(_logLevel,...)    CppSocketsTcpSrvLoggerDbgLogLvlInlineRaw((_logLevel),stdout,__VA_ARGS__)


#endif  //  #ifdef/#else CPPSOCKETS_TCP_SERVER_USE_CINTERNAL_LOGGER
#endif  //  #ifndef CppSocketsTcpSrvLoggerCritical


static void SigHandlerFunction(int a_signo) noexcept {
#ifdef _WIN32
    signal(a_signo, &SigHandlerFunction);
#endif
    CPPUTILS_STATIC_CAST(void, a_signo);
}


class CPPUTILS_DLL_PRIVATE CStprSocks_p
{
public:
    CStprSocks_p();
    void Swap(CStprSocks_p* CPPUTILS_ARG_NN a_pOther);
    ::cpputils::sockets::tcp_socket     wUp;
    ::cpputils::sockets::SysSocket      pol;
private:
    CStprSocks_p(const CStprSocks_p&) = delete;
    CStprSocks_p(CStprSocks_p&&) = delete;
    CStprSocks_p& operator=(const CStprSocks_p&) = delete;
    CStprSocks_p& operator=(CStprSocks_p&&) = delete;
};


class CPPUTILS_DLL_PRIVATE tcp_server_base_p
{
public:
    tcp_server_base::TypeConnectClbk    clbk;
	socket_t					        serv;
    struct StopperData                  stpData;
    sockaddr_in					        servAddr;
    int64_t                             serverTid;
	CPPUTILS_BISTATE_FLAGS_UN(
        shouldRun,
        shouldRunBig,
        serverRunning,
        isCreated,
        hasError,
        inAcceptStack
    )	flags;

public:
    virtual ~tcp_server_base_p() = default;
    tcp_server_base_p();

    int  CreateServer(int a_nPort, bool a_bOnlyLocalHost, bool a_bReuse);
    int  CreateServerRaw(int a_nPort, bool a_bOnlyLocalHost, bool a_bReuse) noexcept;
    void DestroyServer() noexcept;
    int  GetStopperData(StopperData* CPPUTILS_ARG_NN a_pStpData, size_t a_count);
    void RunServer();
    int64_t StopServer() noexcept;

private:
    inline void RunServerInline();
    inline void ServerAcceptInline(struct sockaddr* CPPUTILS_ARG_NN a_bufForRemAddress);

private:
    tcp_server_base_p(const tcp_server_base_p&) = delete;
    tcp_server_base_p(tcp_server_base_p&&) = delete;
    tcp_server_base_p& operator=(const tcp_server_base_p&) = delete;
    tcp_server_base_p& operator=(tcp_server_base_p&&) = delete;
};


class CPPUTILS_DLL_PRIVATE tcp_server_async_p : public tcp_server_base_p
{
public:
    tcp_server_async::TypeExtraCleanClbk    ecClbk;
    ::std::thread                           server_thread;
public:
    tcp_server_async_p();
    int StartAsyncServerOnOtherThreadAndReturn(const tcp_server_base::TypeConnectClbk& a_clbk, const tcp_server_async::TypeExtraCleanClbk& a_ecclb);
private:
    tcp_server_async_p(const tcp_server_async_p&) = delete;
    tcp_server_async_p(tcp_server_async_p&&) = delete;
    tcp_server_async_p& operator=(const tcp_server_async_p&) = delete;
    tcp_server_async_p& operator=(tcp_server_async_p&&) = delete;
};


/*--------------------------------------------------------------------------------------------------------------*/

tcp_server_base::~tcp_server_base()
{
    delete m_serv_base_data_p;
}


tcp_server_base::tcp_server_base()
	:
    m_serv_base_data_p(new tcp_server_base_p())
{
}


tcp_server_base::tcp_server_base(tcp_server_base_p* CPPUTILS_ARG_NN a_serv_base_data_p)
    :
    m_serv_base_data_p(a_serv_base_data_p)
{
}


tcp_server_base::tcp_server_base(tcp_server_base&& a_mM) noexcept
	:
	m_serv_base_data_p(a_mM.m_serv_base_data_p)
{
	a_mM.m_serv_base_data_p = nullptr;
}


tcp_server_base& tcp_server_base::operator=(tcp_server_base&& a_mM) noexcept
{
    tcp_server_base_p* const pThisData = m_serv_base_data_p;
	m_serv_base_data_p = a_mM.m_serv_base_data_p;
	a_mM.m_serv_base_data_p = pThisData;
	return *this;
}


int tcp_server_base::CreateServer(int a_nPort, bool a_bOnlyLocalHost, bool a_bReuse)
{
    const int rtn = m_serv_base_data_p->CreateServer(a_nPort, a_bOnlyLocalHost, a_bReuse);
    if (rtn < 0) {
        return rtn;
    }
    return GetPortNumberFromSocketAddressInline(m_serv_base_data_p->servAddr);
}


void tcp_server_base::DestroyServer() noexcept
{
    m_serv_base_data_p->DestroyServer();
}


void tcp_server_base::ChangeAcceptCallback(const TypeConnectClbk& a_clbk)
{
    m_serv_base_data_p->clbk = a_clbk;
}


const sockaddr_in* tcp_server_base::getSockAddr() const noexcept
{
    return &(m_serv_base_data_p->servAddr);
}


int tcp_server_base::getPortNumber() const noexcept
{
    return GetPortNumberFromSocketAddressInline(m_serv_base_data_p->servAddr);
}


int tcp_server_base::GetStopperData(StopperData* CPPUTILS_ARG_NN a_pStpData, size_t a_count)
{
    return m_serv_base_data_p->GetStopperData(a_pStpData, a_count);
}


/*--------------------------------------------------------------------------------------------------------------*/

tcp_server_async::~tcp_server_async()
{
    StopServer();
    m_serv_base_data_p->DestroyServer();
}


tcp_server_async::tcp_server_async()
    :
    tcp_server_base(new tcp_server_async_p())
{
}


void tcp_server_async::StopServer()
{
    if (m_serv_base_data_p->flags.rd.shouldRun_false) {
        return;
    }

    const int64_t inServerTid = m_serv_base_data_p->serverTid;
    
    if (inServerTid != m_serv_base_data_p->StopServer()) {
        cpputilsAsynSrvDt(m_serv_base_data_p)->server_thread.join();
    }
    else {
        cpputilsAsynSrvDt(m_serv_base_data_p)->server_thread.detach();
    }
}


int tcp_server_async::StartAsyncServerOnOtherThreadAndReturn(const TypeConnectClbk& a_clbk,const TypeExtraCleanClbk& a_ecclb)
{
    if(m_serv_base_data_p->flags.rd.isCreated_false){
        return 1;
    }
    return cpputilsAsynSrvDt(m_serv_base_data_p)->StartAsyncServerOnOtherThreadAndReturn(a_clbk,a_ecclb);
}


int tcp_server_async::CreateAndStartAsyncServerOnOtherThreadAndReturn(
    int a_nPort, const TypeConnectClbk& a_clbk,
    bool a_bOnlyLocalHost, bool a_bReuse,
    const TypeExtraCleanClbk& a_ecclb)
{
    if(m_serv_base_data_p->flags.rd.isCreated_false){
        const int cnCrtRes = m_serv_base_data_p->CreateServer(a_nPort,a_bOnlyLocalHost,a_bReuse);
        if(cnCrtRes){
            return -1;
        }
    }  //  if(m_serv_base_data_p->flags.rd.isCreated_false){
    return cpputilsAsynSrvDt(m_serv_base_data_p)->StartAsyncServerOnOtherThreadAndReturn(a_clbk,a_ecclb);
}


/*--------------------------------------------------------------------------------------------------------------*/

tcp_server_sync::~tcp_server_sync()
{
    StopServer();
    m_serv_base_data_p->DestroyServer();
}


// stops and waits to stop
// can be stopped from accept callback, or from any thread
void tcp_server_sync::StopServer() noexcept
{
    if (m_serv_base_data_p->flags.rd.shouldRun_false) {
        return;
    }
    m_serv_base_data_p->StopServer();
}


// server will run in the same thread, 
// one can stop server by using signal, or from accept callback
int tcp_server_sync::StartSyncServer(const TypeConnectClbk& a_clbk)
{
    if(m_serv_base_data_p->flags.rd.isCreated_false){
        return 1;
    }
    m_serv_base_data_p->clbk = a_clbk;
    m_serv_base_data_p->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    m_serv_base_data_p->flags.wr.shouldRunBig = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    m_serv_base_data_p->RunServer();
    return 0;
}


// server will start in the same thread
// if server is not created in advance, then will be created here
// this call will block the thread
int tcp_server_sync::CreateAndStartSyncServerOnThisThread(
    int a_nPort, const TypeConnectClbk& a_clbk,
    bool a_bOnlyLocalHost, bool a_bReuse)
{
    if(m_serv_base_data_p->flags.rd.isCreated_false){
        const int cnCrtRes = m_serv_base_data_p->CreateServer(a_nPort,a_bOnlyLocalHost,a_bReuse);
        if(cnCrtRes<1){
            return -1;
        }
    }  //  if(m_serv_base_data_p->flags.rd.isCreated_false){
    m_serv_base_data_p->clbk = a_clbk;
    m_serv_base_data_p->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    m_serv_base_data_p->RunServer();
    return 0;
}


/*--------------------------------------------------------------------------------------------------------------*/

inline void tcp_server_base_p::ServerAcceptInline(struct sockaddr* CPPUTILS_ARG_NN a_bufForRemAddress)
{
    struct pollfd vPollFd[4];
    cpputils_poll_arg2 nPollFdCount = 1;
    this->flags.wr.inAcceptStack = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    vPollFd[0].fd = this->serv;
    vPollFd[0].events = POLLIN | POLLRDNORM | POLLRDBAND;
    vPollFd[0].revents = 0;

    vPollFd[1].revents = 0; // we will analyze this, and if POLLIN, we have to read it to prevent socket kernel buffer filling
    if ((this->stpData.pol.sock) != CPPUTILS_SOCKS_CLOSE_SOCK) {
        nPollFdCount = 2;
        vPollFd[1].fd = this->stpData.pol.sock;
        vPollFd[1].events = POLLIN | POLLRDNORM | POLLRDBAND;
    }

    QtUtilsDebug() << "this->flags.rd.shouldRun_false" << this->flags.rd.shouldRun_false << ", nPollFdCount=" << nPollFdCount;
    const int pollRes = CpputilsPoll(vPollFd, nPollFdCount, -1);
    QtUtilsDebug() << "pollRes=" << pollRes;
    if (this->flags.rd.shouldRun_false) {
        this->flags.wr.inAcceptStack = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        return;
    }  //  if (this->flags.rd.shouldRun_true) {

    if (pollRes > 0) {
        if (vPollFd[1].revents & POLLIN) {
            char vcBuff[CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN + 10];
            tcp_socket  aSock(&this->stpData.pol);
            aSock.receiveSngl(vcBuff, sizeof(vcBuff));
            aSock.Release();
        }
        if (vPollFd[0].revents & POLLIN) {
            cpputils_socklen_t addr_len = CPPSOCKETS_ADDR_BUFF_SIZE;
            const socket_t clntSockDescrpt = accept(this->serv,a_bufForRemAddress, &addr_len);
            if (!CHECK_FOR_SOCK_INVALID(clntSockDescrpt)) {
                const struct SysSocket clientSocket = { clntSockDescrpt };
                tcp_socket aIncommingSocket(&clientSocket);
                aIncommingSocket.MakeSocketBlocking();
                this->clbk(aIncommingSocket, *((struct sockaddr_in*)a_bufForRemAddress));
                aIncommingSocket.Close();
            }  //  if (!CHECK_FOR_SOCK_INVALID(clntSockDescrpt)) {
        }  //  if (vPollFd[0].revents & POLLIN) {
    }  //  if (pollRes > 0) {

    this->flags.wr.inAcceptStack = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
}


void tcp_server_base_p::RunServerInline()
{
    union {
        sockaddr        anyAddr;
        sockaddr_in     ipv4;
        sockaddr_in6    ipv6;
        char            vcAddrBuff[CPPSOCKETS_ADDR_BUFF_SIZE];
    }inAddr;

    while (this->flags.rd.shouldRun_true && this->flags.rd.hasError_false) {
        ServerAcceptInline(&(inAddr.anyAddr));
    }
}


tcp_server_base_p::tcp_server_base_p()
{
	this->flags.wr_all = CPPUTILS_BISTATE_MAKE_ALL_BITS_FALSE;
    this->clbk = [](tcp_socket&, const sockaddr_in&) {};
	this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
    this->stpData = { {CPPUTILS_SOCKS_CLOSE_SOCK}, {CPPUTILS_SOCKS_CLOSE_SOCK} };
    this->servAddr = {};
    this->serverTid = 0;
}


void tcp_server_base_p::RunServer()
{
#ifdef _WIN32
    const CinternalSimpleSignalHandlerPointer initialSigintPointer = signal(SIGINT, &SigHandlerFunction);
#else
    struct sigaction initialSigpipeAction;
    struct sigaction newAction;
    memset(&newAction, 0, sizeof(struct sigaction));
    sigemptyset(&newAction.sa_mask);
    newAction.sa_flags = 0;
    newAction.sa_handler = &SigHandlerFunction;
    sigaction(SIGPIPE, &newAction, &initialSigpipeAction);
#endif

    if (!this->clbk) {
        this->clbk = [](tcp_socket&, const sockaddr_in&) ->void {};
    }

    this->serverTid = CinternalGetCurrentTid();
    this->flags.wr.serverRunning = CPPUTILS_BISTATE_MAKE_BITS_TRUE;

    RunServerInline();
    while(this->flags.rd.shouldRunBig_true){
        CinternalSleepInterruptableMs(1);
        RunServerInline();
    }

    this->flags.wr.serverRunning = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    this->serverTid = 0;

#ifdef _WIN32
    signal(SIGFPE, initialSigintPointer);
#else
    sigaction(SIGPIPE, &initialSigpipeAction, nullptr);
#endif

}


int64_t tcp_server_base_p::StopServer() noexcept
{    
    this->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    this->flags.wr.shouldRunBig = CPPUTILS_BISTATE_MAKE_BITS_FALSE;

    const int64_t currentThreadTid = CinternalGetCurrentTid();
    if (currentThreadTid == (this->serverTid)) {
        this->flags.wr.serverRunning = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        return currentThreadTid;
    }

    tcp_socket stpSockS(&this->stpData.stp);
    stpSockS.sendSimple(CPPUTILS_SOCKS_INTERNAL_STP_SRV, CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
    while ((this->flags.rd.serverRunning_true) && (stpSockS.isValid())) {
        CinternalSleepInterruptableMs(2);
        stpSockS.sendSimple(CPPUTILS_SOCKS_INTERNAL_STP_SRV, CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
    }
    stpSockS.Release();
    return currentThreadTid;
}


void tcp_server_base_p::DestroyServer() noexcept
{
    if(this->flags.rd.isCreated_false){
        return;
    }

    if(this->flags.rd.serverRunning_true){        
        CppSocketsTcpSrvLoggerCritical("Before Destroying server, one should stop it");
        return;
    }

    this->servAddr = {};
    this->serverTid = 0;

    if((this->stpData.pol.sock)!=CPPUTILS_SOCKS_CLOSE_SOCK){
        CpputilsCloseSocket(this->stpData.pol.sock);
        this->stpData.pol.sock = CPPUTILS_SOCKS_CLOSE_SOCK;
    }

    if((this->stpData.stp.sock)!=CPPUTILS_SOCKS_CLOSE_SOCK){
        CpputilsCloseSocket(this->stpData.stp.sock);
        this->stpData.stp.sock = CPPUTILS_SOCKS_CLOSE_SOCK;
    }

    if((this->serv)!=CPPUTILS_SOCKS_CLOSE_SOCK){
        CpputilsCloseSocket(this->serv);
        this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
    }

    this->flags.wr_all = CPPUTILS_BISTATE_MAKE_ALL_BITS_FALSE;
}


int tcp_server_base_p::CreateServer(int a_nPort, bool a_bOnlyLocalHost, bool a_bReuse)
{
    int rtn = this->CreateServerRaw(a_nPort, a_bOnlyLocalHost, a_bReuse);
    if (rtn) {
        return rtn;
    }

    rtn = this->GetStopperData(&(this->stpData), 1);
    if (rtn) {
        CpputilsCloseSocket(this->serv);
        this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
        this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        this->flags.wr.isCreated = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
        return rtn;
    }

    return 0;
}


int tcp_server_base_p::CreateServerRaw(int a_nPort, bool a_bOnlyLocalHost, bool a_bReuse) noexcept
{
    this->serv = ::socket(AF_INET, SOCK_STREAM, 0);
    if (CHECK_FOR_SOCK_INVALID(this->serv)) {
        this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
        this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        return(-1);  // no socket
    }
    if (a_bReuse) { int i(1); setsockopt(this->serv, SOL_SOCKET, SO_REUSEADDR, (char*)&i, sizeof(i)); }

	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(struct sockaddr_in));
	addr.sin_family = (unsigned short)AF_INET;
	addr.sin_port = htons((u_short)a_nPort);
	addr.sin_addr.s_addr = htonl((a_bOnlyLocalHost ? INADDR_LOOPBACK : INADDR_ANY));

	MakeSocketNonBlockingInline(this->serv);

	const socklen_t addr_len = sizeof(addr);
	int rtn = bind(this->serv, (struct sockaddr*)&addr, addr_len);
	if (CHECK_FOR_SOCK_ERROR(rtn)) {
		CpputilsCloseSocket(this->serv);
		this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
        this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
		return(-1);  // bind error
	}

	rtn = ::listen(this->serv, 64);
	if (CHECK_FOR_SOCK_ERROR(rtn)) {
		CpputilsCloseSocket(this->serv);
		this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
        this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
		return (-1); // listen error
	}

    rtn = GetSocketAddressInline(this->serv,&(this->servAddr));
    if (CHECK_FOR_SOCK_ERROR(rtn)) {
        CpputilsCloseSocket(this->serv);
        this->serv = CPPUTILS_SOCKS_CLOSE_SOCK;
        this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        return (-1); // listen error
    }

    this->flags.wr.hasError = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
    this->flags.wr.isCreated = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
	return 0;
}


int tcp_server_base_p::GetStopperData(StopperData* CPPUTILS_ARG_NN a_pStpData, size_t a_count)
{
    if (this->flags.rd.isCreated_false) {
        return -1;
    }

    const int64_t inServerTid = this->serverTid;
    const int64_t curTid = CinternalGetCurrentTid();
#ifdef CPPSOCKETS_TCP_SERVER_EXTRA_LOGGING_NEEDED
    static int nIter =0;
    CppSocketsTcpSrvLoggerDebugLogLvl(3,"In: %d, curTid: %" PRId64 ", srvTid: %" PRId64,++nIter,curTid, this->serverTid);
#endif

    cinternal_unnamed_sema_t sema_to_wait_for_accept;
    if (cinternal_unnamed_sema_create(&sema_to_wait_for_accept, 0)) {
        // log on semaphore creation failure
        return -1;
    }  //  if (cinternal_unnamed_sema_create(sema_for_to_finish_p, 0)) {

    cinternal_unnamed_sema_t* sema_for_to_finish_p = nullptr;
    if ((this->flags.rd.serverRunning_true)&&(this->flags.rd.inAcceptStack_false)&&(curTid != (this->serverTid))) {
        sema_for_to_finish_p = new cinternal_unnamed_sema_t();
        if (cinternal_unnamed_sema_create(sema_for_to_finish_p, 0)) {
            // log on semaphore creation failure
            cinternal_unnamed_sema_destroy(&sema_to_wait_for_accept);
            delete sema_for_to_finish_p;
            return -1;
        }  //  if (cinternal_unnamed_sema_create(sema_for_to_finish_p, 0)) {
    }  //  if (this->flags.rd.serverRunning_true) {

    sockaddr_in clientAddr = {};
    const tcp_server_base::TypeConnectClbk* const aClbkIn_p = new tcp_server_base::TypeConnectClbk(this->clbk);
    typedef ::std::function<bool(tcp_socket&, const sockaddr_in&)>	TypeConnectExtraClbk;
    size_t ind(0);
    const TypeConnectExtraClbk* const clbkExtra_p =
        new TypeConnectExtraClbk(
        [this,a_pStpData,a_count,aClbkIn_p,&ind,sema_for_to_finish_p,&clientAddr,&sema_to_wait_for_accept](tcp_socket& a_sock,const sockaddr_in& a_sockAddr) ->bool{

#ifdef CPPSOCKETS_TCP_SERVER_EXTRA_LOGGING_NEEDED
        const int64_t curTid = CinternalGetCurrentTid();
        CppSocketsTcpSrvLoggerDebugLogLvl(3,"Clbk: %d, curTid: %" PRId64 ", srvTid: %" PRId64,nIter,curTid, this->serverTid);
#endif
        QtUtilsDebug() << "a_sockAddr.sin_port="<< a_sockAddr.sin_port<<", clientAddr.sin_port="<< clientAddr.sin_port<<", a_sockAddr.sin_addr.s_addr="<< a_sockAddr.sin_addr.s_addr<<", htonl(INADDR_LOOPBACK)="<< htonl(INADDR_LOOPBACK);
        if((a_sockAddr.sin_port==clientAddr.sin_port)&&(a_sockAddr.sin_addr.s_addr==htonl(INADDR_LOOPBACK))){
            SysSocket aSysSock;
            a_sock.GetSysSocketAndRelease(&aSysSock);
            a_pStpData[ind++].pol.sock = aSysSock.sock;
            cinternal_unnamed_sema_post(&sema_to_wait_for_accept);
            if (ind >= a_count) {
                this->clbk = *aClbkIn_p;
                if(sema_for_to_finish_p){
                    cinternal_unnamed_sema_post(sema_for_to_finish_p);
                }
                else{
                    tcp_socket stpSockS(&this->stpData.stp);
                    this->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_FALSE;
                    stpSockS.sendSimple(CPPUTILS_SOCKS_INTERNAL_STP_SRV, CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
                    stpSockS.Release();
                }
            }  //  if (ind >= a_count) {
            return true;
        }  //  if((a_sockAddr.sin_port==clientAddr.sin_port)&&(a_sockAddr.sin_addr.s_addr==clientAddr.sin_addr.s_addr)){
        return false;
    });  //  this->clbk = [](tcp_socket& a_sock, const sockaddr_in* CPPUTILS_ARG_NN) {

    this->clbk = [clbkExtra_p, aClbkIn_p](tcp_socket& a_sock, const sockaddr_in& a_sockAddr)->void{
        if ((*clbkExtra_p)(a_sock,a_sockAddr)) {
            return;
        }
        (*aClbkIn_p)(a_sock,a_sockAddr);
    };

    QtUtilsDebug() << "Callback set";

    const int cnPort = GetPortNumberFromSocketAddressInline(this->servAddr);
    const uint64_t inFlagsAll = this->flags.wr_all;
    this->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    ::std::thread* const pTmpThread = new ::std::thread([this,a_pStpData, a_count,cnPort,&clientAddr,&sema_to_wait_for_accept]() {
        QtUtilsDebug() << " ";
        tcp_socket pollSocket;
        int rtn = -1;
        for (size_t ind(0); ind < a_count; ) {
            QtUtilsDebug() << "ind="<<ind<<", sock="<<((int)this->serv);
            clientAddr = {};
            rtn = pollSocket.ConnectV4("localhost", cnPort, -1,&clientAddr);
            QtUtilsDebug() << "rtn=" << rtn;
            if (rtn) {
                pollSocket.Close();
                CinternalSleepInterruptableMs(10);
                continue;
            }
            // wait until this connection is accepted
            cinternal_unnamed_sema_wait(&(sema_to_wait_for_accept));
            QtUtilsDebug() << "Sema waited";
            // store stopping socket
            SysSocket aSysSock;
            pollSocket.GetSysSocketAndRelease(&aSysSock);
            a_pStpData[ind++].stp.sock = aSysSock.sock;
        }  //  for (size_t ind(0); ind < a_count; ) {
        QtUtilsDebug() << " ";
    });  //  ::std::thread tmpThread([&stpSocket,cnPort]() {

    if(sema_for_to_finish_p){
        cinternal_unnamed_sema_wait(sema_for_to_finish_p);
        cinternal_unnamed_sema_destroy(sema_for_to_finish_p);
        delete sema_for_to_finish_p;
    }
    else{
        RunServerInline();
    }

    this->flags.wr_all = inFlagsAll;
    this->serverTid = inServerTid;
    cinternal_unnamed_sema_destroy(&sema_to_wait_for_accept);
    pTmpThread->join();
    delete pTmpThread;
    delete clbkExtra_p;
    delete aClbkIn_p;

#ifdef CPPSOCKETS_TCP_SERVER_EXTRA_LOGGING_NEEDED
    CppSocketsTcpSrvLoggerDebugLogLvl(3,"Out: %d, curTid: %" PRId64 ", srvTid: %" PRId64,nIter,curTid, this->serverTid);
#endif

    return 0;
}


/*--------------------------------------------------------------------------------------------------------------*/

tcp_server_async_p::tcp_server_async_p()
    :
    ecClbk([]() {})
{
}


int tcp_server_async_p::StartAsyncServerOnOtherThreadAndReturn(const tcp_server_base::TypeConnectClbk& a_clbk, const tcp_server_async::TypeExtraCleanClbk& a_ecclb)
{
    if (this->flags.rd.shouldRun_true) {
        return 1;  // server already started
    }

    this->clbk = a_clbk;
    this->ecClbk = a_ecclb ? (a_ecclb) : ([]()->void {});
    this->flags.wr.shouldRun = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
    this->flags.wr.shouldRunBig = CPPUTILS_BISTATE_MAKE_BITS_TRUE;

    cinternal_unnamed_sema_t sema_to_wait_for_server_start;
    if (cinternal_unnamed_sema_create(&sema_to_wait_for_server_start, 0)) {
        // log on semaphore creation failure
        return -1;
    }  //  if (cinternal_unnamed_sema_create(sema_for_to_finish_p, 0)) {

    this->server_thread = ::std::thread([this,&sema_to_wait_for_server_start]() {
        this->serverTid = CinternalGetCurrentTid();
        this->flags.wr.serverRunning = CPPUTILS_BISTATE_MAKE_BITS_TRUE;
        cinternal_unnamed_sema_post(&sema_to_wait_for_server_start);
        this->RunServer();
        this->ecClbk();
    });

    cinternal_unnamed_sema_wait(&sema_to_wait_for_server_start);
    cinternal_unnamed_sema_destroy(&sema_to_wait_for_server_start);
    return this->flags.rd.hasError_false ? 0 : -1;
}

/*--------------------------------------------------------------------------------------------------------------*/

CStprSocks::~CStprSocks() noexcept
{
    CloseSockets();
    delete m_data_p;
}


CStprSocks::CStprSocks() noexcept
    :
    m_data_p(new CStprSocks_p())
{
}


CStprSocks::CStprSocks(const StopperData& a_stpDt)
:
    m_data_p(new CStprSocks_p())
{
    SetSockets(a_stpDt);
}


CStprSocks::CStprSocks(CStprSocks&& a_mM) noexcept
    :
    m_data_p(new CStprSocks_p())
{
    m_data_p->Swap(a_mM.m_data_p);
}



CStprSocks& CStprSocks::operator=(CStprSocks&& a_mM) noexcept
{
    m_data_p->Swap(a_mM.m_data_p);
    return *this;
}


void CStprSocks::SetSockets(const StopperData& a_stpDt) noexcept
{
    CloseSockets();
    m_data_p->pol = a_stpDt.pol;
    m_data_p->wUp.ResetFromSysSock(&(a_stpDt.stp));
    tcp_socket sctPoll(&(a_stpDt.pol));
    sctPoll.MakeSocketNonBlocking();
    sctPoll.Release();
}


void CStprSocks::CloseSockets() noexcept
{
    m_data_p->wUp.Close();
    tcp_socket sctPoll(&(m_data_p->pol));
    sctPoll.Close();
}


void CStprSocks::interrupBlockingSocksCall() const noexcept
{
    m_data_p->wUp.send(CPPUTILS_SOCKS_INTERNAL_STP_SRV,CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
}


// >0  returns revent of the poll fd for argument socket
// 0   means timeout,
// -1  poll error, probably EINTR, or
// -2  stopping was done
int CStprSocks::waitForAction(ptrdiff_t a_otherRawSock, int a_timeoutMs) const noexcept
{
    struct pollfd vPollFd[4];
    ::cpputils::sockets::cpputils_poll_arg2 nPollFdCount = 1;
    vPollFd[0].fd = m_data_p->pol.sock;
    vPollFd[0].events = POLLIN | POLLRDNORM | POLLRDBAND;
    vPollFd[0].revents = 0;

    if (a_otherRawSock >= 0) {
        nPollFdCount = 2;
        vPollFd[1].fd = (socket_t)a_otherRawSock;
        vPollFd[1].events = POLLIN | POLLRDNORM | POLLRDBAND;
        vPollFd[1].revents = 0;
    }

    const int pollRes = CpputilsPoll(vPollFd, nPollFdCount, a_timeoutMs);
    if(pollRes<1){
        return pollRes ? (-1) : 0;
    }

    if(vPollFd[0].revents & POLLIN){
        // we have to read buffer for preventing socket kernel buffer overflow
        char vcBuff[CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN + 10];
        tcp_socket  aSock(&(m_data_p->pol));
        aSock.receiveAll(vcBuff, CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
        aSock.Release();
    }

    if(nPollFdCount<2){
        return -2;
    }

    return vPollFd[1].revents;
}


int CStprSocks::waitForAction(const tcp_socket& a_otherSock, int a_timeoutMs) const noexcept
{
    const ptrdiff_t rawSock = a_otherSock.getRawSock();
    return waitForAction(rawSock,a_timeoutMs);
}


int CStprSocks::waitForActionWrp(size_t a_rawSocksCount, ptrdiff_t* a_otherRawSocks_p, pollfd* CPPUTILS_ARG_NN a_pollfdBuff_p, bool* CPPUTILS_ARG_NN a_isStp_p, int a_timeoutMs) const noexcept
{
    for (size_t ind(0); ind < a_rawSocksCount; ++ind) {
        a_pollfdBuff_p[ind].fd = (socket_t)a_otherRawSocks_p[ind];
        a_pollfdBuff_p[ind].events = POLLIN | POLLRDNORM | POLLRDBAND;
        a_pollfdBuff_p[ind].revents = 0;
    }
    return waitForActionRaw(a_rawSocksCount,a_pollfdBuff_p,a_isStp_p,a_timeoutMs);
}


// >0  returns number of FDs has read data
// 0   means timeout,
// <0  poll error, probably EINTR, or
int CStprSocks::waitForActionRaw(size_t a_rawSocksCount, pollfd* CPPUTILS_ARG_NN a_pollfdBuff_p, bool* CPPUTILS_ARG_NN a_isStp_p, int a_timeoutMs) const noexcept
{
    a_pollfdBuff_p[a_rawSocksCount].fd = m_data_p->pol.sock;
    a_pollfdBuff_p[a_rawSocksCount].events = POLLIN | POLLRDNORM | POLLRDBAND;
    a_pollfdBuff_p[a_rawSocksCount].revents = 0;

    const int pollRes = CpputilsPoll(a_pollfdBuff_p,(cpputils_poll_arg2)(a_rawSocksCount+1), a_timeoutMs);

    if(a_pollfdBuff_p[a_rawSocksCount].revents & POLLIN){
        // we have to read buffer for preventing socket kernel buffer overflow
        char vcBuff[CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN + 10];
        tcp_socket  aSock(&(m_data_p->pol));
        aSock.receiveAll(vcBuff, CPPUTILS_SOCKS_INTERNAL_STP_SRV_LEN);
        aSock.Release();
        *a_isStp_p = true;
    }
    else{
        *a_isStp_p = false;
    }

    return pollRes;
}


void CStprSocks::wait(int a_timeoutMs) const noexcept
{
    waitForAction(-1, a_timeoutMs);
}


CStprSocks_p::CStprSocks_p()
{
    this->pol.sock = CPPUTILS_SOCKS_CLOSE_SOCK;
}


void CStprSocks_p::Swap(CStprSocks_p* CPPUTILS_ARG_NN a_pOther)
{
    const ::cpputils::sockets::SysSocket thisPol = this->pol;
    this->wUp.ReplaceWithOtherSocket(&(a_pOther->wUp));
    this->pol = a_pOther->pol;
    a_pOther->pol = thisPol;
}


}}  //  namespace cpputils { namespace sockets{
