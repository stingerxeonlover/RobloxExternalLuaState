// language: C++20, file: Instance.hpp, target: Windows 11, MSVC
#pragma once

#include "Memory.hpp"
#include "Offsets.hpp"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace detail {
    inline bool rtti_name_equals(const char* name, const char* lit) noexcept {
        for (int i = 0; i < 64; ++i) {
            const char c = name[i];
            if (c != lit[i]) {
                return false;
            }
            if (c == '\0') {
                return true;
            }
        }
        return false;
    }

    inline bool rtti_name_looks_rbx(const char* name) noexcept {
        if (name[0] != '.' || name[1] != '?' || name[2] != 'A' || name[3] != 'V') {
            return false;
        }
        for (int i = 4; i < 58; ++i) {
            if (name[i] == '\0') {
                return false;
            }
            if (name[i] == '@' && name[i + 1] == 'R' && name[i + 2] == 'B'
                && name[i + 3] == 'X' && name[i + 4] == '@' && name[i + 5] == '@') {
                return true;
            }
        }
        return false;
    }

    inline bool rtti_class_name(
        const ProcessMemory& mem,
        const ReadableMap& map,
        uintptr_t instance,
        std::array<char, 64>& out
    ) noexcept {
        if (!map.contains(instance, sizeof(uintptr_t))) {
            return false;
        }

        const uintptr_t vft = mem.read<uintptr_t>(instance);
        if (!vft || !map.contains(vft - 0x8, sizeof(uintptr_t))) {
            return false;
        }

        const uintptr_t col = mem.read<uintptr_t>(vft - 0x8);
        if (!col || !map.contains(col + 0x0C, 0x0C)) {
            return false;
        }

        const uint32_t td_rva = mem.read<uint32_t>(col + 0x0C);
        const uint32_t self_rva = mem.read<uint32_t>(col + 0x14);
        const uintptr_t base = col - self_rva;
        const uintptr_t td = base + td_rva;

        if (!map.contains(td + 0x10, out.size())) {
            return false;
        }

        out.fill('\0');
        return mem.read_bytes(td + 0x10, out.data(), out.size() - 1);
    }

    inline bool rtti_is_rbx_instance(
        const ProcessMemory& mem,
        const ReadableMap& map,
        uintptr_t instance
    ) noexcept {
        std::array<char, 64> name{};
        if (!rtti_class_name(mem, map, instance, name)) {
            return false;
        }
        return rtti_name_looks_rbx(name.data());
    }

    inline bool looks_like_children_vector(
        const ProcessMemory& mem,
        const ReadableMap& map,
        uintptr_t begin,
        uintptr_t end
    ) noexcept {
        const uintptr_t count = (end - begin) / 0x10;
        const uintptr_t sample = count < 6 ? count : 6;
        if (sample == 0) {
            return false;
        }

        for (uintptr_t i = 0; i < sample; ++i) {
            const uintptr_t elem = begin + i * 0x10;
            if (!map.contains(elem, sizeof(uintptr_t))) {
                return false;
            }
            const uintptr_t child = mem.read<uintptr_t>(elem);
            if (!child || !rtti_is_rbx_instance(mem, map, child)) {
                return false;
            }
        }
        return true;
    }

    inline uintptr_t find_script_context_in_range(
        const ProcessMemory& mem,
        const ReadableMap& map,
        uintptr_t begin,
        uintptr_t end
    ) noexcept {
        int n = 0;
        std::array<char, 64> name{};

        for (uintptr_t it = begin; it < end && n < 0x4000; it += 0x10, ++n) {
            if (!map.contains(it, sizeof(uintptr_t))) {
                break;
            }
            const uintptr_t child = mem.read<uintptr_t>(it);
            if (!child) {
                continue;
            }
            if (rtti_class_name(mem, map, child, name)
                && rtti_name_equals(name.data(), ".?AVScriptContext@RBX@@")) {
                return child;
            }
        }
        return 0;
    }

    inline bool looks_like_lua_state(
        const ProcessMemory& mem,
        const ReadableMap& map,
        uintptr_t candidate
    ) noexcept {
        if (!map.contains(candidate, Offsets::LuaState::StructSize)) {
            return false;
        }

        std::array<uint8_t, Offsets::LuaState::StructSize> buf{};
        if (!mem.read_bytes(candidate, buf.data(), buf.size())) {
            return false;
        }

        auto field = [&](uintptr_t offset) noexcept -> uintptr_t {
            uintptr_t val = 0;
            std::memcpy(&val, buf.data() + offset, sizeof(val));
            return val;
        };

        if (buf[Offsets::LuaState::Tt] != Offsets::LuaState::LuaTThread) {
            return false;
        }

        const uintptr_t global = field(Offsets::LuaState::Global);
        const uintptr_t top = field(Offsets::LuaState::Top);
        const uintptr_t base = field(Offsets::LuaState::Base);
        const uintptr_t stack_last = field(Offsets::LuaState::StackLast);
        const uintptr_t stack = field(Offsets::LuaState::Stack);
        const uintptr_t gt = field(Offsets::LuaState::Gt);

        if (!global || !map.contains(global, sizeof(uintptr_t))) {
            return false;
        }
        if (!stack || !base || !top || !stack_last) {
            return false;
        }
        if (!map.contains(stack, sizeof(uintptr_t)) || !map.contains(stack_last, sizeof(uintptr_t))) {
            return false;
        }
        if (!(stack <= base && base <= top && top <= stack_last)) {
            return false;
        }
        if (!gt || !map.contains(gt + Offsets::LuaState::Tt, 1)) {
            return false;
        }

        return mem.read<uint8_t>(gt + Offsets::LuaState::Tt) == Offsets::LuaState::LuaTTable;
    }
}

inline uintptr_t GetDataModel(const ProcessMemory& mem) noexcept {
    if (!Offsets::FakeDataModel::FakeDatamodel || !Offsets::FakeDataModel::FakeDatamodelToRealDataModel) {
        return 0;
    }

    const uintptr_t fake_dm = mem.read<uintptr_t>(mem.module_base() + Offsets::FakeDataModel::FakeDatamodel);
    if (!fake_dm) {
        return 0;
    }

    return mem.read<uintptr_t>(fake_dm + Offsets::FakeDataModel::FakeDatamodelToRealDataModel);
}

inline uintptr_t GetScriptContext(
    const ProcessMemory& mem,
    const ReadableMap& map,
    uintptr_t data_model
) noexcept {
    if (!data_model || !map.contains(data_model, 0x308)) {
        return 0;
    }

    for (uintptr_t probe = 0x08; probe <= 0x300; probe += 0x08) {
        const uintptr_t container = mem.read<uintptr_t>(data_model + probe);
        if (!container || !map.contains(container, 0x10)) {
            continue;
        }

        const uintptr_t begin = mem.read<uintptr_t>(container);
        const uintptr_t end = mem.read<uintptr_t>(container + 0x8);
        if (begin < 0x10000 || end < 0x10000 || begin >= end) {
            continue;
        }

        const uintptr_t span = end - begin;
        if ((span & 0xF) != 0 || span > 0x40000) {
            continue;
        }
        if (!map.contains(begin, sizeof(uintptr_t)) || !map.contains(end - 0x10, 0x10)) {
            continue;
        }

        if (!detail::looks_like_children_vector(mem, map, begin, end)) {
            continue;
        }

        if (const uintptr_t sc = detail::find_script_context_in_range(mem, map, begin, end)) {
            return sc;
        }
    }

    return 0;
}

inline uintptr_t GetLuaState(
    const ProcessMemory& mem,
    const ReadableMap& map,
    uintptr_t script_context
) noexcept {
    if (!script_context || !map.contains(script_context, sizeof(uintptr_t))) {
        return 0;
    }

    if (Offsets::Extra::RequireBypass) {
        mem.write<uint8_t>(script_context + Offsets::Extra::RequireBypass, 1);
    }

    auto vmval1 = [](uint32_t a, uint32_t b) noexcept -> uint32_t { return b - a; };
    auto vmval2 = [](uint32_t a, uint32_t b) noexcept -> uint32_t { return a + b; };
    auto vmval3 = [](uint32_t a, uint32_t b) noexcept -> uint32_t { return a ^ b; };
    auto vmval4 = [](uint32_t a, uint32_t b) noexcept -> uint32_t { return a - b; };

    auto enc_test = [&](uintptr_t address, uint32_t e0, uint32_t e1, auto&& op) noexcept -> uintptr_t {
        const uint32_t low = op(static_cast<uint32_t>(address), e0);
        const uint32_t high = op(static_cast<uint32_t>(address), e1);
        const uintptr_t ptr = (static_cast<uint64_t>(high) << 32) | static_cast<uint64_t>(low);

        if (!ptr || !detail::looks_like_lua_state(mem, map, ptr)) {
            return 0;
        }

        const uintptr_t global = mem.read<uintptr_t>(ptr + Offsets::LuaState::Global);
        if (!global || !map.contains(global + Offsets::LuaState::GlobalMainThread, sizeof(uintptr_t))) {
            return 0;
        }

        const uintptr_t main_thread = mem.read<uintptr_t>(global + Offsets::LuaState::GlobalMainThread);
        if (!detail::looks_like_lua_state(mem, map, main_thread)) {
            return 0;
        }

        return main_thread;
    };

    for (uintptr_t offset = 0; offset <= 0x1000; offset += 0x8) {
        const uintptr_t address = script_context + offset;
        if (!map.contains(address, sizeof(uint64_t))) {
            continue;
        }

        uint32_t encrypted[2]{};
        if (!mem.read_bytes(address, encrypted, sizeof(encrypted))) {
            continue;
        }

        const uint32_t e0 = encrypted[0];
        const uint32_t e1 = encrypted[1];
        if (e0 == 0 && e1 == 0) {
            continue;
        }

        if (const uintptr_t p = enc_test(address, e0, e1, vmval1)) return p;
        if (const uintptr_t p = enc_test(address, e0, e1, vmval2)) return p;
        if (const uintptr_t p = enc_test(address, e0, e1, vmval3)) return p;
        if (const uintptr_t p = enc_test(address, e0, e1, vmval4)) return p;
    }

    return 0;
}
