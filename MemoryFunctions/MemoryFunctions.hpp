#pragma once
#include <mach/mach.h>
#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

// Owns a Mach task port for a process and reads/writes that process's memory.
// Every operation returns a kern_return_t; pass it to mach_error_string() for a message.
class RemoteProcess {
public:
    // Attaches to pid with task_for_pid(). Check ok() / status() afterwards.
    explicit RemoteProcess(pid_t pid);
    // The calling process itself; always succeeds. Used by the tests.
    static RemoteProcess self();

    ~RemoteProcess();
    RemoteProcess(const RemoteProcess&) = delete;
    RemoteProcess& operator=(const RemoteProcess&) = delete;

    bool ok() const { return status_ == KERN_SUCCESS; }
    kern_return_t status() const { return status_; }

    kern_return_t read_bytes(uintptr_t addr, std::span<std::byte> out) const;

    // Writes in.size() bytes at addr. If the memory is read-only this returns
    // KERN_PROTECTION_FAILURE, unless force is set: then the pages are made writable,
    // written, and given back their original protection.
    kern_return_t write_bytes(uintptr_t addr, std::span<const std::byte> in, bool force = false) const;

    template <class T>
    kern_return_t read(uintptr_t addr, T& out) const {
        static_assert(std::is_trivially_copyable_v<T>, "only plain bytes can be copied between processes");
        return read_bytes(addr, std::as_writable_bytes(std::span(&out, 1)));
    }

    template <class T>
    kern_return_t write(uintptr_t addr, const T& value, bool force = false) const {
        static_assert(std::is_trivially_copyable_v<T>, "only plain bytes can be copied between processes");
        return write_bytes(addr, std::as_bytes(std::span(&value, 1)), force);
    }

    // Reads a NUL-terminated string of at most max_len characters.
    kern_return_t read_cstring(uintptr_t addr, std::string& out, size_t max_len = 256) const;

    // Addresses in readable+writable memory holding value, at most max_results of them.
    template <class T>
    std::vector<uintptr_t> find(const T& value, size_t max_results = 1000) const {
        static_assert(std::is_trivially_copyable_v<T>, "only plain bytes can be searched for");
        return find_bytes(std::as_bytes(std::span(&value, 1)), alignof(T), max_results);
    }

    // Addresses, multiples of alignment, in readable+writable memory where pattern occurs.
    std::vector<uintptr_t> find_bytes(std::span<const std::byte> pattern, size_t alignment,
                                      size_t max_results) const;

private:
    RemoteProcess(mach_port_t task, kern_return_t status, bool owns_port);

    mach_port_t task_ = MACH_PORT_NULL;
    kern_return_t status_ = KERN_FAILURE;
    bool owns_port_ = false;
};
