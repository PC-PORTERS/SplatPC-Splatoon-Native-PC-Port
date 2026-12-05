#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Mods/ModLoader.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <thread>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static constexpr uint32_t RingCapacity = 4096u;
static constexpr uint32_t RingTargetFrames = 1024u;
static std::array<float, RingCapacity * 2u> AudioRing{};
static std::atomic<uint64_t> RingWrite{0};
static std::atomic<uint64_t> RingRead{0};
static std::atomic<uint32_t> ProducerWake{0};
static std::atomic<bool> ProducerStop{false};
static std::thread ProducerThread;
static float LastOutL{0.0f};
static float LastOutR{0.0f};

static void RenderToRing(uint64_t& Write) {
    std::array<float, AxFrameSamples * 2u> Block{};
    SndCoreRenderFrames(Block.data(), AxFrameSamples);
    Mods::OnAudioFrames(Block.data(), AxFrameSamples);

    const uint32_t Pos = static_cast<uint32_t>(Write & (RingCapacity - 1u));
    const uint32_t First = std::min<uint32_t>(AxFrameSamples, RingCapacity - Pos);
    std::memcpy(&AudioRing[Pos * 2u], Block.data(), size_t(First) * 2u * sizeof(float));
    if (First < AxFrameSamples) {
        std::memcpy(AudioRing.data(), Block.data() + First * 2u, size_t(AxFrameSamples - First) * 2u * sizeof(float));
    }
    Write += AxFrameSamples;
    RingWrite.store(Write, std::memory_order_release);
}

static void AudioProducerLoop() {
    while (!ProducerStop.load(std::memory_order_relaxed)) {
        uint64_t Write = RingWrite.load(std::memory_order_relaxed);
        const uint64_t Read = RingRead.load(std::memory_order_acquire);
        while (!ProducerStop.load(std::memory_order_relaxed) && (Write - Read) + AxFrameSamples <= RingTargetFrames) {
            RenderToRing(Write);
        }
        if (ProducerStop.load(std::memory_order_relaxed)) break;
        const uint32_t Seq = ProducerWake.load(std::memory_order_acquire);
        if ((Write - RingRead.load(std::memory_order_acquire)) < RingTargetFrames / 2u) continue;
        ProducerWake.wait(Seq, std::memory_order_relaxed);
    }
}

void StartAudioRing() {
    StopAudioRing();
    RingWrite.store(0u, std::memory_order_relaxed);
    RingRead.store(0u, std::memory_order_relaxed);
    ProducerWake.store(0u, std::memory_order_relaxed);
    ProducerStop.store(false, std::memory_order_relaxed);
    LastOutL = 0.0f;
    LastOutR = 0.0f;
    uint64_t PrefillWrite = 0u;
    while (PrefillWrite + AxFrameSamples <= RingTargetFrames / 2u) RenderToRing(PrefillWrite);
    ProducerThread = std::thread(AudioProducerLoop);
}

void StopAudioRing() {
    ProducerStop.store(true, std::memory_order_relaxed);
    ProducerWake.fetch_add(1u, std::memory_order_release);
    ProducerWake.notify_all();
    if (ProducerThread.joinable()) ProducerThread.join();
}

void ReadAudioRing(float* Out, uint32_t Frames) {
    const uint64_t Read = RingRead.load(std::memory_order_relaxed);
    const uint64_t Write = RingWrite.load(std::memory_order_acquire);
    const uint64_t Avail = Write > Read ? (Write - Read) : 0u;
    const uint32_t Copy = static_cast<uint32_t>(std::min<uint64_t>(Frames, Avail));

    if (Copy > 0u) {
        const uint32_t Pos = static_cast<uint32_t>(Read & (RingCapacity - 1u));
        const uint32_t First = std::min<uint32_t>(Copy, RingCapacity - Pos);
        std::memcpy(Out, &AudioRing[Pos * 2u], size_t(First) * 2u * sizeof(float));
        if (First < Copy) {
            std::memcpy(Out + First * 2u, AudioRing.data(), size_t(Copy - First) * 2u * sizeof(float));
        }
        RingRead.store(Read + Copy, std::memory_order_release);
        LastOutL = Out[(Copy - 1u) * 2u];
        LastOutR = Out[(Copy - 1u) * 2u + 1u];
    }
    for (uint32_t N = Copy; N < Frames; ++N) {
        LastOutL *= 0.9f;
        LastOutR *= 0.9f;
        Out[N * 2u] = LastOutL;
        Out[N * 2u + 1u] = LastOutR;
    }

    if ((Avail - Copy) < RingTargetFrames / 2u) {
        ProducerWake.fetch_add(1u, std::memory_order_release);
        ProducerWake.notify_one();
    }
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
