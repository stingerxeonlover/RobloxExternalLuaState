// language: C++20, file: Memory.hpp, target: Windows 11, MSVC
#pragma once

#include <windows.h>
#include <tlhelp32.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct HandleCloser {
    void operator()(HANDLE h) const noexcept {
        if (h && h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
};

using UniqueHandle = std::unique_ptr<void, HandleCloser>;

struct MemoryRegion {
    uintptr_t low;
    uintptr_t high;
};

class ReadableMap {
public:
    void build(HANDLE proc) {
        regions_.clear();
        if (!proc) {
            return;
        }

        constexpr DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY
            | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

        MEMORY_BASIC_INFORMATION mbi{};
        uintptr_t address = 0x10000;

        while (address < 0x7FFFFFFFFFFFull
            && VirtualQueryEx(proc, reinterpret_cast<LPCVOID>(address), &mbi, sizeof(mbi)) == sizeof(mbi)) {
            const uintptr_t low = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            const uintptr_t high = low + mbi.RegionSize;

            if (mbi.State == MEM_COMMIT
                && (mbi.Protect & readable) != 0
                && (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0) {
                if (!regions_.empty() && regions_.back().high == low) {
                    regions_.back().high = high;
                } else {
                    regions_.push_back({ low, high });
                }
            }

            if (high <= address) {
                break;
            }
            address = high;
        }
    }

    bool contains(uintptr_t address, size_t length = sizeof(uintptr_t)) const noexcept {
        size_t lo = 0;
        size_t hi = regions_.size();
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            if (regions_[mid].high <= address) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo < regions_.size()
            && address >= regions_[lo].low
            && address + length <= regions_[lo].high;
    }

private:
    std::vector<MemoryRegion> regions_;
};

class ProcessMemory {
public:
    bool attach(std::wstring_view process_name, bool with_write = false) noexcept {
        pid_ = find_process_id(process_name);
        if (!pid_) {
            return false;
        }

        DWORD access = PROCESS_VM_READ | PROCESS_QUERY_INFORMATION;
        if (with_write) {
            access |= PROCESS_VM_WRITE | PROCESS_VM_OPERATION;
        }

        HANDLE raw = OpenProcess(access, FALSE, pid_);
        if (!raw && with_write) {
            raw = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid_);
        }
        if (!raw) {
            return false;
        }

        handle_.reset(raw);
        module_base_ = find_module_base(pid_, process_name);
        return module_base_ != 0;
    }

    bool is_attached() const noexcept {
        return handle_ != nullptr && module_base_ != 0;
    }

    template <typename T>
    bool read(uintptr_t address, T& out) const noexcept {
        if (!handle_ || !address) {
            return false;
        }
        SIZE_T bytes_read = 0;
        return ReadProcessMemory(handle_.get(), reinterpret_cast<LPCVOID>(address), &out, sizeof(T), &bytes_read)
            && bytes_read == sizeof(T);
    }

    template <typename T>
    T read(uintptr_t address) const noexcept {
        T value{};
        read(address, value);
        return value;
    }

    template <typename T>
    bool write(uintptr_t address, const T& value) const noexcept {
        if (!handle_ || !address) {
            return false;
        }
        SIZE_T bytes_written = 0;
        return WriteProcessMemory(handle_.get(), reinterpret_cast<LPVOID>(address), &value, sizeof(T), &bytes_written)
            && bytes_written == sizeof(T);
    }

    bool read_bytes(uintptr_t address, void* buffer, size_t size) const noexcept {
        if (!handle_ || !address || !buffer || !size) {
            return false;
        }
        SIZE_T bytes_read = 0;
        return ReadProcessMemory(handle_.get(), reinterpret_cast<LPCVOID>(address), buffer, size, &bytes_read)
            && bytes_read == size;
    }

    std::string read_string(uintptr_t address) const {
        if (!address) {
            return {};
        }

        const int32_t length = read<int32_t>(address + 0x10);
        if (length <= 0 || length > 4096) {
            return {};
        }

        const uintptr_t data_ptr = (length >= 16)
            ? read<uintptr_t>(address)
            : address;

        if (!data_ptr) {
            return {};
        }

        std::string result(static_cast<size_t>(length), '\0');
        if (!read_bytes(data_ptr, result.data(), static_cast<size_t>(length))) {
            return {};
        }
        return result;
    }

    HANDLE handle() const noexcept { return handle_.get(); }
    uintptr_t module_base() const noexcept { return module_base_; }
    DWORD pid() const noexcept { return pid_; }

private:
    static DWORD find_process_id(std::wstring_view process_name) noexcept {
        UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        if (!snap || snap.get() == INVALID_HANDLE_VALUE) {
            return 0;
        }

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (!Process32FirstW(snap.get(), &entry)) {
            return 0;
        }

        do {
            if (_wcsicmp(entry.szExeFile, process_name.data()) == 0) {
                return entry.th32ProcessID;
            }
        } while (Process32NextW(snap.get(), &entry));

        return 0;
    }

    static uintptr_t find_module_base(DWORD pid, std::wstring_view module_name) noexcept {
        UniqueHandle snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
        if (!snap || snap.get() == INVALID_HANDLE_VALUE) {
            return 0;
        }

        MODULEENTRY32W mod{};
        mod.dwSize = sizeof(mod);
        if (!Module32FirstW(snap.get(), &mod)) {
            return 0;
        }

        do {
            if (_wcsicmp(mod.szModule, module_name.data()) == 0) {
                return reinterpret_cast<uintptr_t>(mod.modBaseAddr);
            }
        } while (Module32NextW(snap.get(), &mod));

        return 0;
    }

    UniqueHandle handle_{};
    DWORD pid_ = 0;
    uintptr_t module_base_ = 0;
};
