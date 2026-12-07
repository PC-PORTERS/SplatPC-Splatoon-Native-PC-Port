#pragma once

#include <cstdint>
#include <string_view>

namespace SplatPortEngine::Renderer::Vulkan::DebugDiag {

struct DrawDiagInfo {
    uint32_t FboId{0};
    uint32_t Cb0Id{0};
    uint32_t Cb0Fmt{0};
    uint32_t DbId{0};
    uint32_t DbFmt{0};
    uint32_t ProgId{0};
    uint32_t Prim{0};
    uint32_t Count{0};
    int32_t VpX{0};
    int32_t VpY{0};
    int32_t VpW{0};
    int32_t VpH{0};
    bool ScissorTest{false};
    int32_t ScX{0};
    int32_t ScY{0};
    int32_t ScW{0};
    int32_t ScH{0};
    bool ClipUpperLeft{false};
    bool HalfZ{false};
    bool DepthTest{false};
    bool DepthWrite{false};
    uint32_t DepthFunc{0};
    bool Cull{false};
    uint32_t CullFace{0};
    uint32_t FrontFace{0};
    uint8_t BlendMask{0};
    uint8_t ColorMask0{0};
    uint32_t InputCount{0};
    uint8_t LogicOp{0xCCu};
};

// Returns true when verbose Vulkan/GX2 render diagnostics are enabled (SPLAT_VK_DEBUG=1).
bool Enabled();

// Returns true when capturing a single-frame pass/draw snapshot.
bool IsCaptureFrame();

// Returns true when Vulkan validation layers should be enabled by default.
bool ValidationEnabledByDefault();

void NoteDummyTexture(uint32_t ProgId, uint32_t Stage, uint32_t Unit, uint32_t Dim, bool Integer, bool Shadow,
                      uint32_t TexAddr, uint32_t Fmt, uint32_t W, uint32_t H, const char* Reason);

void NoteNullVertex(uint32_t ProgId, uint32_t Sem, int32_t Loc, uint32_t BufSlot, uint32_t GuestFmt, uint32_t Addr,
                    uint32_t Size, uint32_t Stride, const char* Reason);

void NoteZeroUbo(uint32_t ProgId, uint32_t Stage, uint32_t Bank, uint32_t Addr, uint32_t Size, const char* Reason);

void NoteDrawSkip(const char* Reason, uint32_t ProgId, uint32_t Prim, uint32_t Count, uint32_t FboId);

void NoteProgramFail(const char* Reason, uint32_t AddrA, uint32_t AddrB, uint32_t ExtraA, uint32_t ExtraB);

void NoteTexUploadSkip(const char* Reason, uint32_t TexAddr, uint32_t Slot, uint32_t Fmt, uint32_t Dim, uint32_t W,
                       uint32_t H);

void NoteClear(const char* Kind, uint32_t FboId, bool Valid, uint32_t ColorMask, bool HasDepth, float R, float G,
               float B, float A, double Depth, uint32_t W, uint32_t H);

void NoteTargetCreate(const char* Kind, uint32_t Addr, uint32_t Gx2Fmt, uint32_t VkFmt, uint32_t W, uint32_t H,
                      uint32_t Pw, uint32_t Ph);

void NoteLogicOp(uint32_t ProgId, uint8_t LogicOp, bool Enabled, uint32_t FboId);

void NoteFirstFormat(const char* Kind, uint32_t Gx2Fmt, uint32_t VkFmt, uint32_t SwizzleWord, uint32_t W, uint32_t H);

void NoteFramePresent(uint64_t Draws, uint64_t ValErrors, uint64_t ValWarnings);

void NoteDrawSummary(const DrawDiagInfo& Info);

void NoteScanCopy(bool Gamepad, uint32_t CbAddr, uint32_t TargetId, uint32_t W, uint32_t H, uint32_t Fmt);

void NoteModHook(const char* Kind, uint32_t ColorId, uint32_t DepthId, uint32_t W, uint32_t H, uint32_t Count);

void Reset();

} // namespace SplatPortEngine::Renderer::Vulkan::DebugDiag
