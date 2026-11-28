#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static void CurlGlobalInitMem(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void CurlGlobalCleanup(CPUState* Cpu) {
    (void)Cpu;
}

void RegisterCurl(CPUState* Cpu) {
#ifdef ADDR_curl_global_init_mem
    SPLAT_NET_REG(Cpu, ADDR_curl_global_init_mem, "curl_global_init_mem", CurlGlobalInitMem);
#endif
#ifdef ADDR_curl_global_cleanup
    SPLAT_NET_REG(Cpu, ADDR_curl_global_cleanup, "curl_global_cleanup", CurlGlobalCleanup);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
