#include "Cafe/Nsysnet.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe {

void RegisterNsysnet(CPUState* Cpu) {
    NsysnetDetail::InstallErrProbe();
    NsysnetDetail::InstallIdleKick();
    NsysnetDetail::RegisterSockets(Cpu);
    NsysnetDetail::RegisterIo(Cpu);
    NsysnetDetail::RegisterSelect(Cpu);
    NsysnetDetail::RegisterDns(Cpu);
    NsysnetDetail::RegisterAc(Cpu);
    NsysnetDetail::RegisterCurl(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe
