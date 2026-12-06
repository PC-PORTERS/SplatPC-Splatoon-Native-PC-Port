#pragma once

#include "Ir/IrTypes.hpp"
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Recompiler::Ir {

struct IrFunction {
    std::string Name{};
    uint32_t EntryAddr{0};

    std::deque<BasicBlock> Blocks{};
    std::unordered_map<uint32_t, uint32_t> AddrToBlock{};
    std::unordered_map<uint32_t, std::vector<uint32_t>> IndirectJumpTargets{};

    uint32_t NextTempId{0};
    uint32_t NextBlockId{0};

    BasicBlock& AddBlock(uint32_t GuestStart = 0) {
        BasicBlock Blk;
        Blk.Id = NextBlockId++;
        Blk.GuestStart = GuestStart;
        Blocks.push_back(std::move(Blk));
        if (GuestStart) AddrToBlock[GuestStart] = Blocks.back().Id;
        return Blocks.back();
    }

    BasicBlock* BlockById(uint32_t Id) {
        for (auto& B : Blocks) {
            if (B.Id == Id) return &B;
        }
        return nullptr;
    }

    const BasicBlock* BlockById(uint32_t Id) const {
        for (const auto& B : Blocks) {
            if (B.Id == Id) return &B;
        }
        return nullptr;
    }

    BasicBlock* BlockAtAddr(uint32_t Addr) {
        auto It = AddrToBlock.find(Addr);
        return It != AddrToBlock.end() ? BlockById(It->second) : nullptr;
    }

    VReg AllocTemp() { return VReg::Temp(NextTempId++); }
    bool Empty() const noexcept { return Blocks.empty(); }

    const BasicBlock* EntryBlock() const {
        for (const auto& B : Blocks) {
            if (B.IsEntry) return &B;
        }
        return Blocks.empty() ? nullptr : &Blocks.front();
    }
};

struct IrDataSection {
    std::string Name{};
    uint32_t GuestAddr{0};
    std::vector<uint8_t> Data{};
    bool ReadOnly{false};
    bool Executable{false};
};

struct IrModule {
    std::string Name{};
    bool IsRpx{false};

    std::vector<IrFunction> Functions{};
    std::vector<IrDataSection> DataSections{};

    std::unordered_map<uint32_t, std::string> AddrToName{};
    std::unordered_map<std::string, uint32_t> NameToAddr{};
    std::unordered_map<std::string, std::vector<std::string>> Imports{};
    std::unordered_map<std::string, uint32_t> Exports{};

    IrFunction& AddFunction(std::string FuncName, uint32_t Entry) {
        IrFunction F;
        F.Name = std::move(FuncName);
        F.EntryAddr = Entry;
        Functions.push_back(std::move(F));
        return Functions.back();
    }

    IrFunction* FunctionAt(uint32_t Addr) {
        for (auto& F : Functions) {
            if (F.EntryAddr == Addr) return &F;
        }
        return nullptr;
    }

    const IrFunction* FunctionAt(uint32_t Addr) const {
        for (const auto& F : Functions) {
            if (F.EntryAddr == Addr) return &F;
        }
        return nullptr;
    }

    IrFunction* FunctionNamed(const std::string& Nm) {
        for (auto& F : Functions) {
            if (F.Name == Nm) return &F;
        }
        return nullptr;
    }

    std::optional<std::string> SymbolAt(uint32_t Addr) const {
        auto It = AddrToName.find(Addr);
        return It != AddrToName.end() ? std::optional<std::string>(It->second) : std::nullopt;
    }

    void AddSymbol(uint32_t Addr, std::string SymName) {
        AddrToName[Addr] = SymName;
        NameToAddr[SymName] = Addr;
    }
};

} // namespace SplatPortEngine::Recompiler::Ir
