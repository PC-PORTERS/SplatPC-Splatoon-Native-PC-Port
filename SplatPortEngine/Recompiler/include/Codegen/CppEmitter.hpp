#pragma once

#include "Codegen/Naming.hpp"
#include "Core/Linker.hpp"
#include "Core/RpxModule.hpp"
#include "Ir/IrModule.hpp"
#include <filesystem>
#include <ostream>
#include <set>
#include <unordered_set>

namespace SplatPortEngine::Recompiler::Codegen {

struct EmitConfig {
    bool EmitComments{false};
    bool EmitGuestAddrLabels{true};
    bool Verbose{false};
    bool EmitDataSections{true};
    bool UseGoto{true};
    uint32_t FunctionsPerFile{250};
    uint32_t MaxInstructionsPerShard{25000};
    uint32_t IsolateInstructionThreshold{2800};
    std::string RuntimeHeader{"Core/RuntimeApi.hpp"};
    std::set<uint32_t> Hooked{};
};

class CppEmitter {
public:
    CppEmitter(const Ir::IrModule& Module, const Core::Rpx::RpxModule& RpxModule, const Core::Linker::Linker& LinkerRef,
               NamingContext Names, EmitConfig Config = {});

    bool Emit(const std::filesystem::path& OutDir);
    void EmitFunction(const Ir::IrFunction& Func, std::ostream& Out);
    void EmitHeader(std::ostream& Out);
    void EmitData(std::ostream& Out);

    std::string_view LastError() const noexcept { return LastErrorText; }

private:
    bool WriteGeneratedFile(const std::filesystem::path& Path, std::string_view Content);
    bool EmitModuleSupportFiles(const std::filesystem::path& OutDir, const std::string& Hdr,
                                const std::string& InlineHdr);
    bool EmitFunctionShards(const std::filesystem::path& OutDir, const std::string& Hdr, const std::string& InlineHdr,
                            std::set<std::string>& OutLiveParts);
    void EmitFilePrologue(std::ostream& Out);
    void EmitBlock(const Ir::BasicBlock& Block, const Ir::IrFunction& Func, std::ostream& Out, int Indent);
    void EmitInstr(const Ir::IrInstr& Instr, std::ostream& Out, int Indent);
    bool EmitControlFlowInstr(const Ir::IrInstr& Instr, std::ostream& Out, const std::string& Pad,
                              const std::string& AddrPrefix);

    std::string FormatOperand(const Ir::IrOperand& Op) const;
    std::string FormatVReg(const Ir::VReg& Vr) const;
    std::string ResolveTarget(const Ir::IrInstr& Instr, size_t Index) const;

    bool IsInlineCandidate(const Ir::IrFunction& Func) const;
    void CollectInlineCandidates();
    void EmitInlineHeader(std::ostream& Out);
    std::string InlineName(uint32_t Addr) const;
    std::string DirectCall(uint32_t Addr) const;
    void DeclareTemps(const Ir::IrFunction& Func, std::ostream& Out, int Indent);

    const Ir::IrModule& Ir;
    const Core::Rpx::RpxModule& Rpx;
    const Core::Linker::Linker& Linker;
    NamingContext Names;
    EmitConfig Config;
    std::string LastErrorText;
    std::set<uint32_t> InlineCandidates{};

    const Ir::IrFunction* CurrentFunc{nullptr};
    std::set<uint32_t> FpTemps{};
};

} // namespace SplatPortEngine::Recompiler::Codegen
