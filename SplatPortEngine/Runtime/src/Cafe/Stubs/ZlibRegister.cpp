#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/OsCommon.hpp"

namespace SplatPortEngine::Runtime::Cafe {

void RegisterZlibBridge(CPUState* Cpu) {
#ifdef ADDR_deflate
    OsRegister(Cpu, ADDR_deflate, ZlibDeflate);
#endif
#ifdef ADDR_deflateBound
    OsRegister(Cpu, ADDR_deflateBound, ZlibDeflateBound);
#endif
#ifdef ADDR_deflateEnd
    OsRegister(Cpu, ADDR_deflateEnd, ZlibDeflateEnd);
#endif
#ifdef ADDR_deflateInit2_
    OsRegister(Cpu, ADDR_deflateInit2_, ZlibDeflateInit2);
#endif
#ifdef ADDR_inflate
    OsRegister(Cpu, ADDR_inflate, ZlibInflate);
#endif
#ifdef ADDR_inflateEnd
    OsRegister(Cpu, ADDR_inflateEnd, ZlibInflateEnd);
#endif
#ifdef ADDR_inflateInit2_
    OsRegister(Cpu, ADDR_inflateInit2_, ZlibInflateInit2);
#endif
#ifdef ADDR_inflateInit_
    OsRegister(Cpu, ADDR_inflateInit_, ZlibInflateInit);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
