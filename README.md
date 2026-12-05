# Memory Editor for macOS

Memory Editor for macOS v0.1. It reads and changes values in the memory of another running process.

## Motivation

Windows has a fairly standard, documented API for editing another process's memory.
This program aims to serve as an introduction to using the macOS APIs in this context.

## Features

- Read and write `int` (32-bit), `char`, strings (character data) and pointers
- Search a process's writable memory for an `int` value
- Optionally write to read-only memory: the pages are made writable for the write, then restored

## Prerequisites

- macOS
- A C++20 compiler (Xcode or the Command Line Tools)
- CMake 3.16 or later

## Building

```console
$ ./install.sh
```

This builds `build/MemoryEditor`, the tutorial program `build/dummyprogram` and the tests (`ctest --test-dir build`).
To install `MemoryEditor` into `/usr/local/bin`, run `sudo cmake --install build`.

## Usage

```console
$ sudo ./build/MemoryEditor [pid]
```

Addresses are entered in hex (the `0x` is optional). Integers can be decimal or hex with `0x`.

Opening another process with `task_for_pid` requires:

- root, so run it with `sudo`
- a target that isn't protected: Apple's system binaries (SIP) and apps built with the hardened runtime can't be opened.
  Programs you compile yourself, like the tutorial program, work.

### Running without sudo

macOS also lets a program open other processes if it is signed with the
`com.apple.security.cs.debugger` entitlement, as debuggers are. Build with signing turned on:

```console
$ cmake -S . -B build -DMEMORYEDITOR_SIGN=ON
$ cmake --build build
$ ./build/MemoryEditor <pid>
```

This ad-hoc signs `MemoryEditor` with [`MemoryEditor.entitlements`](MemoryEditor.entitlements); no Apple
developer account is needed. It opens ordinary programs you run, such as the tutorial program. It still
can't open SIP-protected or hardened-runtime processes; that takes root, and some can't be opened at all.

## How it works

`MemoryEditor` uses the Mach kernel interfaces that macOS inherited from NeXT. They are barely documented by
Apple, but the kernel (XNU) source is public, and its `.defs` files describe each call. Everything is in
[`MemoryFunctions/MemoryFunctions.cpp`](MemoryFunctions/MemoryFunctions.cpp):

| Call | What it does here |
|---|---|
| `task_for_pid` | Gets the task port for a pid: the handle for controlling that process |
| `mach_vm_read_overwrite` | Copies bytes from the target into a local buffer |
| `mach_vm_write` | Copies bytes from a local buffer into the target |
| `mach_vm_region` | Walks the target's memory regions and their protections (used by search) |
| `mach_vm_protect` | Makes read-only pages writable for a forced write, then restores them |

One undocumented detail: writing to a read-only page fails with `KERN_INVALID_ADDRESS`, the same error as an
unmapped address. `write_bytes` checks the region's protection to tell the two apart.

## Tutorial

1. Build the project, then run the tutorial program in one terminal: `./build/dummyprogram`.
   It prints its pid and the address and value of each of its variables.
2. In a second terminal run `sudo ./build/MemoryEditor <pid>` (no `sudo` needed with a signed build).
3. Choose `e`, enter one of the printed addresses and its type, then enter a new value.
4. Press ENTER in the tutorial program to see the change.

To edit `varString`, use the address it prints (the address of its characters) with type `string`.
Writing a shorter string ends it early; writing a longer one overwrites whatever follows it, and the editor
asks before doing that.

To find a value without knowing its address, choose `s` and enter the value, for example `123456`.

## TODO

- Support more data types
- Narrow a search down over several passes
- Add a GUI

## Further Reading

For an in-depth implementation, I'll happily point you to the wonderful program
[Bit Slicer](https://github.com/zorgiepoo/Bit-Slicer).
I don't aim to replace it, just to help unravel the mysteries of macOS.
