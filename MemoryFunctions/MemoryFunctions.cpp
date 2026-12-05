#include "MemoryFunctions.hpp"

#include <mach/mach_vm.h>

#include <algorithm>
#include <cstring>

namespace {
// Smallest page size macOS uses; reads that stop at this boundary never cross a page.
constexpr uintptr_t kPageSize = 4096;
}  // namespace

RemoteProcess::RemoteProcess(pid_t pid) {
    status_ = task_for_pid(mach_task_self(), pid, &task_);
    owns_port_ = status_ == KERN_SUCCESS;
}

RemoteProcess::RemoteProcess(mach_port_t task, kern_return_t status, bool owns_port)
    : task_(task), status_(status), owns_port_(owns_port) {}

RemoteProcess RemoteProcess::self() {
    return RemoteProcess(mach_task_self(), KERN_SUCCESS, false);
}

RemoteProcess::~RemoteProcess() {
    if (owns_port_) mach_port_deallocate(mach_task_self(), task_);
}

kern_return_t RemoteProcess::read_bytes(uintptr_t addr, std::span<std::byte> out) const {
    // Unlike vm_read, this copies into our buffer instead of allocating new pages.
    mach_vm_size_t got = 0;
    kern_return_t kr = mach_vm_read_overwrite(task_, addr, out.size(),
                                              reinterpret_cast<mach_vm_address_t>(out.data()), &got);
    if (kr == KERN_SUCCESS && got != out.size()) kr = KERN_FAILURE;
    return kr;
}

kern_return_t RemoteProcess::write_bytes(uintptr_t addr, std::span<const std::byte> in, bool force) const {
    const auto data = reinterpret_cast<vm_offset_t>(in.data());
    const auto size = static_cast<mach_msg_type_number_t>(in.size());
    kern_return_t kr = mach_vm_write(task_, addr, data, size);
    // The kernel reports a read-only page as KERN_INVALID_ADDRESS, the same as an unmapped one.
    if (kr != KERN_INVALID_ADDRESS && kr != KERN_PROTECTION_FAILURE) return kr;

    // Find the region holding addr, to tell the two apart and to restore its protection.
    mach_vm_address_t region = addr;
    mach_vm_size_t region_size = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object_name = MACH_PORT_NULL;
    if (mach_vm_region(task_, &region, &region_size, VM_REGION_BASIC_INFO_64,
                       reinterpret_cast<vm_region_info_t>(&info), &count, &object_name) != KERN_SUCCESS ||
        region > addr || addr + in.size() > region + region_size || (info.protection & VM_PROT_WRITE)) {
        return kr;  // unmapped, spans regions, or failed for another reason
    }
    if (!force) return KERN_PROTECTION_FAILURE;

    const mach_vm_address_t start = addr & ~(kPageSize - 1);
    const mach_vm_size_t length = ((addr + in.size() + kPageSize - 1) & ~(kPageSize - 1)) - start;
    // VM_PROT_COPY makes a private copy, so shared/file-backed pages can be written too.
    kr = mach_vm_protect(task_, start, length, false, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != KERN_SUCCESS) return kr;
    kr = mach_vm_write(task_, addr, data, size);
    mach_vm_protect(task_, start, length, false, info.protection);
    return kr;
}

kern_return_t RemoteProcess::read_cstring(uintptr_t addr, std::string& out, size_t max_len) const {
    out.clear();
    char buf[kPageSize];
    while (out.size() < max_len) {
        // Read up to the end of the page only, so a string just before unmapped memory still reads.
        size_t chunk = std::min<size_t>(max_len - out.size(), kPageSize - (addr % kPageSize));
        kern_return_t kr = read_bytes(addr, std::as_writable_bytes(std::span(buf, chunk)));
        if (kr != KERN_SUCCESS) return kr;
        const char* nul = static_cast<const char*>(std::memchr(buf, '\0', chunk));
        out.append(buf, nul ? static_cast<size_t>(nul - buf) : chunk);
        if (nul) break;
        addr += chunk;
    }
    return KERN_SUCCESS;
}

std::vector<uintptr_t> RemoteProcess::find_bytes(std::span<const std::byte> pattern, size_t alignment,
                                                 size_t max_results) const {
    constexpr mach_vm_size_t kChunk = 1 << 20;
    std::vector<uintptr_t> results;
    if (pattern.empty() || alignment == 0 || max_results == 0) return results;
    const size_t n = pattern.size();
    std::vector<std::byte> buf;

    mach_vm_address_t region = 0;
    while (true) {
        mach_vm_size_t size = 0;
        vm_region_basic_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;  // in/out: reset every call
        mach_port_t object_name = MACH_PORT_NULL;
        if (mach_vm_region(task_, &region, &size, VM_REGION_BASIC_INFO_64,
                           reinterpret_cast<vm_region_info_t>(&info), &count, &object_name) != KERN_SUCCESS) {
            break;  // no more regions
        }
        const vm_prot_t rw = VM_PROT_READ | VM_PROT_WRITE;
        if ((info.protection & rw) == rw) {
            const mach_vm_address_t end = region + size;
            for (mach_vm_address_t start = region; start < end; start += kChunk) {
                // Read n-1 extra bytes so a match across the chunk boundary is still found.
                buf.resize(std::min<mach_vm_size_t>(kChunk + n - 1, end - start));
                if (read_bytes(start, buf) != KERN_SUCCESS) continue;
                for (size_t off = 0; off < kChunk && off + n <= buf.size(); off += alignment) {
                    if (std::memcmp(buf.data() + off, pattern.data(), n) == 0) {
                        results.push_back(start + off);
                        if (results.size() >= max_results) return results;
                    }
                }
            }
        }
        region += size;
    }
    return results;
}
