#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/BackendDetail.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Backends {

void Backend::QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Gx2::QueryBegin(Type, Address, Mem);
}

void Backend::QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Gx2::QueryEnd(Type, Address, Mem);
}

bool Backend::QueryGetOcclusionResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    return Backends::Gx2::QueryResult(Address, Output, Mem);
}

bool Backend::QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    return Backends::Gx2::QueryResult(Address, Output, Mem);
}

void Backend::QueryPoll() {
    Backends::Gx2::QueryPoll();
}
void Backend::QueryPollCompleted() {
    Backends::Gx2::QueryPollCompleted();
}
void Backend::QueryServiceWaiter() {
    Backends::Gx2::QueryServiceWaiter();
}

void Backend::QueryBeginConditionalRender(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    Backends::Gx2::ConditionalBegin(Type, Address, NoWait, PixelsPass, Mem);
}
void Backend::QueryEndConditionalRender() {
    Backends::Gx2::ConditionalEnd();
}

void Backend::ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    Backends::Gx2::ConditionalBegin(Type, Address, NoWait, PixelsPass, Mem);
}

void Backend::ConditionalEnd() {
    Backends::Gx2::ConditionalEnd();
}

bool Backend::QueryGetStreamOutStatsResult(uint32_t, uint32_t Output, uint8_t* Mem) {
    if (Output && Detail::GuestMemAccessible(Mem, Output, 16u)) {
        const std::array<uint8_t, 16> Zero{};
        Detail::GuestMemWrite(Mem, Output, Zero.data(), 16u);
    }
    return true;
}

void Backend::PerfInit(uint32_t, uint8_t*) {}
void Backend::PerfFree() {}
void Backend::PerfFrameStart() {}
void Backend::PerfFrameEnd() {}
void Backend::PerfPassStart(uint32_t) {}
void Backend::PerfPassEnd(uint32_t) {}
void Backend::PerfTagStart(uint32_t) {}
void Backend::PerfTagEnd(uint32_t) {}
void Backend::PerfTagEnable(uint32_t) {}
void Backend::PerfTagEnableAll() {}
void Backend::PerfTagDisableAll() {}
bool Backend::PerfTagIsEnabled(uint32_t) {
    return false;
}
void Backend::PerfPrintFrameResults() {}
void Backend::PerfPrintTagResults() {}
void Backend::PerfMetricsClear() {}
uint32_t Backend::PerfGetCollectionMethod() {
    return 0;
}
void Backend::PerfSetCollectionMethod(uint32_t) {}
uint32_t Backend::PerfGetNumPasses() {
    return 0;
}
bool Backend::PerfGetPassCoherEnable() {
    return false;
}
void Backend::PerfSetPassCoherEnable(bool) {}
bool Backend::PerfGetResultByFrame(uint32_t, uint8_t*) {
    return false;
}
bool Backend::PerfGetResultByTagId(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::PerfGetResultByTagSequence(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::PerfMetricEnable(uint32_t) {}
bool Backend::PerfMetricGetEnabled(uint32_t) {
    return false;
}
bool Backend::PerfMetricIsEnabled(uint32_t) {
    return false;
}
void Backend::InitPerfMetric(uint32_t, uint8_t*) {}
float Backend::GetPerfMetricF32(uint32_t) {
    return 0.0f;
}
uint64_t Backend::GetPerfMetricU64(uint32_t) {
    return 0;
}
uint32_t Backend::GetPerfMetricType(uint32_t) {
    return 0;
}
void Backend::SampleCounters(uint32_t, uint8_t*) {}
void Backend::SampleCountersEx(uint32_t, uint8_t*) {}
void Backend::StartCounters() {}
void Backend::StopCounters() {}
void Backend::ResetCounters() {}
void Backend::ResetCounterInfo(uint32_t, uint8_t*) {}
void Backend::InitCounterInfo(uint32_t, uint8_t*) {}
void Backend::SetCounterInfo(uint32_t, uint8_t*) {}
bool Backend::GetCounterResult(uint32_t, uint8_t*) {
    return false;
}
bool Backend::GetCounterResultEx(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::GetCounterResultSize(uint32_t) {
    return 0;
}
uint32_t Backend::GetCounterSetting(uint32_t) {
    return 0;
}

} // namespace SplatPortEngine::Renderer::Backends
