// language: C++20, file: Offsets.hpp, target: Windows 11, MSVC
#pragma once

#include <cstdint>

namespace Offsets {
    namespace FakeDataModel {
        // RVA from module base; re-derive per target build.
        inline constexpr uintptr_t FakeDatamodel = 0x9b1ef88;
        inline constexpr uintptr_t FakeDatamodelToRealDataModel = 0x1f8;
    }

    namespace Extra {
        inline constexpr uintptr_t RequireBypass = 0xBE0;
    }

    // Luau lua_State / global_State layout offsets (x64).
    namespace LuaState {
        inline constexpr size_t StructSize = 136;
        inline constexpr uintptr_t Tt = 0x01;
        inline constexpr uintptr_t Global = 0x18;
        inline constexpr uintptr_t Base = 0x20;
        inline constexpr uintptr_t StackLast = 0x28;
        inline constexpr uintptr_t Top = 0x38;
        inline constexpr uintptr_t Stack = 0x40;
        inline constexpr uintptr_t Gt = 0x68;
        inline constexpr uintptr_t GlobalMainThread = 0xA8;

        inline constexpr uint8_t LuaTTable = 6;
        inline constexpr uint8_t LuaTThread = 9;
    }
}
