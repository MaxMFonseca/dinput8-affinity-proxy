# dinput8 Affinity Helper

A small, dependency-free Windows C++ DLL that changes the CPU affinity of the process that loads it.

The configuration is a simple text file (`affinity.cfg`); no JSON/TOML library or other third-party dependency is required.

## What it does

When the DLL is loaded:

1. `DllMain` starts a worker thread.
2. The worker reads `affinity.cfg` from the DLL directory.
3. It waits for the configured delay.
4. It reads the process's current CPU affinity mask.
5. It removes the configured logical processors from that mask.
6. It applies the resulting mask with `SetProcessAffinityMask`.

The effective operation is:

```text
new_affinity = current_affinity & ~exclude_mask
```

The helper never enables a CPU that was already disabled for the process.

## Configuration

`affinity.cfg`:

```ini
# Delay before changing process affinity, in seconds.
delay=2.0

# Logical processors to exclude.
exclude=0,2
```

### `delay`

Seconds to wait before applying the affinity change. Floating-point values are accepted.

Examples:

```ini
delay=0
```

```ini
delay=5.5
```

Default when the config file is missing: `2.0` seconds.

### `exclude`

Comma-separated logical CPU indices to remove from the current affinity mask.

Examples:

```ini
exclude=0
```

```ini
exclude=0,2,4,6
```

An empty value is also valid:

```ini
exclude=
```

This leaves the process affinity unchanged.

Default when the config file is missing: CPU `0` is excluded.

Lines beginning with `#` or `;` are comments. Whitespace around keys, values, and CPU indices is ignored.

Unknown keys, malformed values, negative delays, or CPU indices outside the pointer-sized affinity mask abort the worker without changing affinity.

## Important: this is not yet a complete dinput8 proxy

The project builds a DLL named `dinput8.dll`, but it currently contains only the affinity helper.

It does **not** forward the exports of the real Windows `dinput8.dll`. If the target application imports DirectInput functions from `dinput8.dll`, those exports must be proxied/forwarded before this can safely replace the application's normal `dinput8.dll`.

This matters for games such as Elden Ring and mod-loader configurations that use `dinput8.dll` as a proxy entry point.

## Requirements

- Windows 10/11
- CMake 3.20+
- Visual Studio 2022 / MSVC recommended
- C++20 compiler

There are no external C++ dependencies and CMake does not download anything.

The DLL architecture must match the target process:

- 64-bit target -> x64 build
- 32-bit target -> Win32/x86 build

## Build with Visual Studio 2022

Open **x64 Native Tools Command Prompt for VS 2022** or a Developer Command Prompt and run:

```bat
cd dinput8-affinity-proxy
cmake -S . -B build -A x64
cmake --build build --config Release
```

The DLL will normally be:

```text
build\Release\dinput8.dll
```

For a 32-bit target:

```bat
cmake -S . -B build32 -A Win32
cmake --build build32 --config Release
```

## Build with Ninja

From an MSVC developer shell:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The output is normally:

```text
build\dinput8.dll
```

## Runtime layout

The affinity configuration is looked up relative to the DLL itself:

```text
TargetFolder\
    dinput8.dll
    affinity.cfg
```

Example configuration:

```ini
delay=2.0
exclude=0,2
```

## Affinity behavior

If the process currently has CPUs `0-7` enabled and the configuration is:

```ini
exclude=0,2
```

then:

```text
current: 11111111
exclude: 00000101
result:  11111010
```

The implementation refuses to apply a mask that would leave the process with no available logical processors.

## Processor-group limitation

`SetProcessAffinityMask` uses a pointer-sized mask. An x64 build therefore directly represents CPU indices `0-63` in the current processor group; an x86 build represents `0-31`.

Systems with multiple Windows processor groups may require group-aware APIs for complete control across more than 64 logical processors.

## Loader-lock note

Windows calls `DllMain` while holding the loader lock. The implementation keeps `DllMain` small and moves config parsing, sleeping, and affinity changes onto a worker thread.

`CreateThread` from `DllMain` is still subject to Windows DLL-initialization restrictions. A production proxy should prefer a normal post-load initialization point when the host or loader provides one.
