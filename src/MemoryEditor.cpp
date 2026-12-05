#include <mach/mach_error.h>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "MemoryEditorConfig.h"
#include "MemoryFunctions.hpp"

namespace {

enum class Type { Int, Char, String, Pointer };

std::string to_hex(uint64_t value) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "0x%llX", static_cast<unsigned long long>(value));
    return buf;
}

// Prints text, reads one line and trims it. nullopt means end of input.
std::optional<std::string> prompt(const std::string& text) {
    std::cout << text << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) return std::nullopt;
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos) return std::string();
    return line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
}

bool confirm(const std::string& question) {
    auto answer = prompt(question + " (y/n): ");
    return answer && (*answer == "y" || *answer == "Y");
}

std::optional<uint64_t> parse_unsigned(std::string_view s, int base) {
    if (s.empty()) return std::nullopt;
    uint64_t value = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value, base);
    if (ec != std::errc() || end != s.data() + s.size()) return std::nullopt;
    return value;
}

std::string_view strip_hex_prefix(std::string_view s) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s.remove_prefix(2);
    return s;
}

// Addresses are always hex, with or without 0x.
std::optional<uint64_t> parse_address(std::string_view s) {
    return parse_unsigned(strip_hex_prefix(s), 16);
}

// Decimal, or hex with 0x. Accepts INT32_MIN..UINT32_MAX so 0xFFFFFFFF works.
std::optional<int32_t> parse_int32(std::string_view s) {
    bool negative = !s.empty() && s[0] == '-';
    if (negative) s.remove_prefix(1);
    std::string_view digits = strip_hex_prefix(s);
    auto magnitude = parse_unsigned(digits, digits.size() == s.size() ? 10 : 16);
    if (!magnitude) return std::nullopt;
    if (negative) {
        if (*magnitude > 0x80000000ULL) return std::nullopt;
        return static_cast<int32_t>(-static_cast<int64_t>(*magnitude));
    }
    if (*magnitude > UINT32_MAX) return std::nullopt;
    return static_cast<int32_t>(static_cast<uint32_t>(*magnitude));
}

std::optional<Type> parse_type(const std::string& s) {
    if (s == "0" || s == "int") return Type::Int;
    if (s == "1" || s == "string") return Type::String;
    if (s == "2" || s == "char") return Type::Char;
    if (s == "3" || s == "pointer" || s == "ptr") return Type::Pointer;
    return std::nullopt;
}

void report_failure(const char* what, uintptr_t addr, kern_return_t kr) {
    std::cout << what << " " << to_hex(addr) << " failed: " << mach_error_string(kr) << '\n';
}

// Reads and prints the value at addr. Returns false if it can't be read.
bool show(const RemoteProcess& proc, uintptr_t addr, Type type) {
    kern_return_t kr = KERN_SUCCESS;
    std::cout << "Value at " << to_hex(addr) << ": ";
    switch (type) {
        case Type::Int: {
            int32_t v = 0;
            if ((kr = proc.read(addr, v)) == KERN_SUCCESS)
                std::cout << v << " (" << to_hex(static_cast<uint32_t>(v)) << ")\n";
            break;
        }
        case Type::Char: {
            char c = 0;
            if ((kr = proc.read(addr, c)) == KERN_SUCCESS) {
                if (c >= 0x20 && c < 0x7F) std::cout << '\'' << c << "' ";
                std::cout << "(" << static_cast<int>(static_cast<unsigned char>(c)) << ")\n";
            }
            break;
        }
        case Type::String: {
            std::string s;
            if ((kr = proc.read_cstring(addr, s)) == KERN_SUCCESS)
                std::cout << '"' << s << "\" (" << s.size() << " chars)\n";
            break;
        }
        case Type::Pointer: {
            uintptr_t p = 0;
            if ((kr = proc.read(addr, p)) == KERN_SUCCESS) std::cout << to_hex(p) << '\n';
            break;
        }
    }
    if (kr != KERN_SUCCESS) {
        std::cout << '\n';
        report_failure("Reading", addr, kr);
        return false;
    }
    return true;
}

// Parses text as a value of the given type. Returns its bytes, or nullopt if invalid.
std::optional<std::vector<std::byte>> encode(const RemoteProcess& proc, uintptr_t addr, Type type,
                                             const std::string& text) {
    auto bytes_of = [](const auto& v) {
        auto b = std::as_bytes(std::span(&v, 1));
        return std::vector<std::byte>(b.begin(), b.end());
    };
    switch (type) {
        case Type::Int:
            if (auto v = parse_int32(text)) return bytes_of(*v);
            std::cout << "Not a 32-bit integer (use decimal, or hex with 0x).\n";
            return std::nullopt;
        case Type::Char:
            if (text.size() == 1) return bytes_of(text[0]);
            std::cout << "Enter exactly one character.\n";
            return std::nullopt;
        case Type::Pointer:
            if (auto v = parse_address(text)) return bytes_of(static_cast<uintptr_t>(*v));
            std::cout << "Not a hex address.\n";
            return std::nullopt;
        case Type::String: {
            std::string current;
            proc.read_cstring(addr, current);
            if (text.size() > current.size() &&
                !confirm("That is longer than the current string (" + std::to_string(current.size()) +
                         " chars) and may overwrite the memory after it. Write anyway?")) {
                return std::nullopt;
            }
            auto b = std::as_bytes(std::span(text.c_str(), text.size() + 1));  // include the NUL
            return std::vector<std::byte>(b.begin(), b.end());
        }
    }
    return std::nullopt;
}

void edit(const RemoteProcess& proc) {
    std::optional<uint64_t> addr;
    while (!addr) {
        auto line = prompt("Address (hex): ");
        if (!line) return;
        if (!(addr = parse_address(*line))) std::cout << "Not a hex address.\n";
    }
    std::optional<Type> type;
    while (!type) {
        auto line = prompt("Type (0 int, 1 string, 2 char, 3 pointer): ");
        if (!line) return;
        if (!(type = parse_type(*line))) std::cout << "Unknown type.\n";
    }
    if (!show(proc, *addr, *type)) return;

    auto text = prompt("New value (empty to leave unchanged): ");
    if (!text || text->empty()) return;
    auto bytes = encode(proc, *addr, *type, *text);
    if (!bytes) return;

    kern_return_t kr = proc.write_bytes(*addr, *bytes);
    if (kr == KERN_PROTECTION_FAILURE &&
        confirm("That memory is read-only. Make it writable just for this write?")) {
        kr = proc.write_bytes(*addr, *bytes, true);
    }
    if (kr != KERN_SUCCESS) {
        report_failure("Writing", *addr, kr);
        return;
    }
    std::cout << "Written. ";
    show(proc, *addr, *type);
}

void search(const RemoteProcess& proc) {
    constexpr size_t kMaxResults = 1000, kMaxShown = 50;
    auto line = prompt("Int value to search for: ");
    if (!line) return;
    auto value = parse_int32(*line);
    if (!value) {
        std::cout << "Not a 32-bit integer (use decimal, or hex with 0x).\n";
        return;
    }
    std::cout << "Searching writable memory...\n";
    auto hits = proc.find(*value, kMaxResults);
    std::cout << hits.size() << (hits.size() == kMaxResults ? "+" : "") << " match(es)\n";
    for (size_t i = 0; i < hits.size() && i < kMaxShown; ++i) std::cout << "  " << to_hex(hits[i]) << '\n';
    if (hits.size() > kMaxShown) std::cout << "  ...\n";
}

void usage(const char* argv0) {
    std::cout << "Usage: sudo " << argv0 << " [pid]\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    std::cout << "MemoryEditor version " << MemoryEditor_VERSION_MAJOR << "." << MemoryEditor_VERSION_MINOR
              << "\n";
    if (argc > 2 || (argc == 2 && (std::strcmp(argv[1], "-h") == 0 || std::strcmp(argv[1], "--help") == 0))) {
        usage(argv[0]);
        return argc > 2 ? 2 : 0;
    }

    std::optional<uint64_t> pid;
    if (argc == 2) {
        if (!(pid = parse_unsigned(argv[1], 10))) {
            usage(argv[0]);
            return 2;
        }
    }
    while (!pid) {
        auto line = prompt("Enter pid: ");
        if (!line) return 1;
        if (!(pid = parse_unsigned(*line, 10))) std::cout << "Not a pid.\n";
    }

    RemoteProcess proc(static_cast<pid_t>(*pid));
    if (!proc.ok()) {
        std::cerr << "task_for_pid(" << *pid << ") failed: " << mach_error_string(proc.status()) << "\n"
                  << "Run as root (sudo), or build with -DMEMORYEDITOR_SIGN=ON (see the README).\n"
                  << "Processes protected by SIP or the hardened runtime can't be opened.\n";
        return 1;
    }
    std::cout << "Attached to pid " << *pid << ".\n";

    while (true) {
        auto cmd = prompt("\n[e]dit a value, [s]earch for an int, [q]uit: ");
        if (!cmd || *cmd == "q" || *cmd == "Q") break;
        if (*cmd == "e" || *cmd == "E") {
            edit(proc);
        } else if (*cmd == "s" || *cmd == "S") {
            search(proc);
        } else if (!cmd->empty()) {
            std::cout << "Unknown command.\n";
        }
    }
    return 0;
}
