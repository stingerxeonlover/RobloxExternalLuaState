// language: C++20, file: ExternalExecutor.cpp, target: Windows 11, MSVC
#include "Memory.hpp"
#include "Offsets.hpp"
#include "Instance.hpp"
#include <cstdio>
#include <string_view>

int main() {
    ProcessMemory mem;
    constexpr std::wstring_view target = L"RobloxPlayerBeta.exe";

    if (!mem.attach(target, true)) {
        std::printf("[-] failed to attach to target process (pid=%lu)\n", mem.pid());
        return 1;
    }

    std::printf("[+] attached: pid=%lu base=0x%llX\n",
        mem.pid(),
        static_cast<unsigned long long>(mem.module_base()));

    ReadableMap map;
    map.build(mem.handle());

    const uintptr_t data_model = GetDataModel(mem);
    if (!data_model) {
        std::printf("[-] DataModel not found (verify Offsets::FakeDataModel)\n");
        return 1;
    }
    std::printf("[+] DataModel: 0x%llX\n", static_cast<unsigned long long>(data_model));

    const uintptr_t script_context = GetScriptContext(mem, map, data_model);
    if (!script_context) {
        std::printf("[-] ScriptContext not found via RTTI scan\n");
        return 1;
    }
    std::printf("[+] ScriptContext: 0x%llX\n", static_cast<unsigned long long>(script_context));

    const uintptr_t lua_state = GetLuaState(mem, map, script_context);
    if (!lua_state) {
        std::printf("[-] LuaState not found via VMValue scan (verify Offsets::LuaState)\n");
        return 1;
    }
    std::printf("[+] LuaState: 0x%llX\n", static_cast<unsigned long long>(lua_state));

    return 0;
}
