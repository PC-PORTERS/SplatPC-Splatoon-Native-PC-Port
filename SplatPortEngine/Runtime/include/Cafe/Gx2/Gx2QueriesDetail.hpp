#pragma once

#include "Core/OsCommon.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct QueryGeneration {
    uint64_t Issued{0};
    uint64_t Executed{0};
    uint64_t Published{0};
    bool Listed{false};
    bool Ended{false};
    uint64_t Serial{UINT64_MAX};
    uint32_t PendingReads{0};
    uint64_t LastVisible{0};
    uint64_t PublishedSamples{0};
    bool HasSamples{false};
};

std::mutex& QueryGenMutex();
std::unordered_map<uint32_t, QueryGeneration>& QueryGenerations();
std::mutex& QuerySeqMutex();
std::condition_variable& QuerySeqCv();
uint64_t& QuerySeqValue();
void BumpQuerySeq();
bool ReadPublishedQuery(uint32_t Address, uint8_t* Mem, uint64_t& Samples);

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
