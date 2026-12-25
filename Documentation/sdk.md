# IronOS SDK

`scripts/ironos-sdk.sh` builds ring-3 applications against the headers and
runtime in this repository. Zig 0.13 is the only compiler dependency.

## Build an application

```sh
./scripts/ironos-sdk.sh build examples/hello/hello.c build/sdk/hello.apc --package
```

The command compiles `user/runtime/ironos_native.c`, `user/runtime/ironos_rt.c`,
`lib/vsprintf.c`, `user/lib/crc32.c` and every file under `user/lib/io/` into
`build/sdk-obj/`, compiles the application source, links a shared object with
entry `_start`, and calls `mexi-pack` when `--package` is present.

The application exports `int ironos_main(int argc, char **argv)` and includes
`ironos_rt.h` plus `<ironos/io/io.h>`. Only the native runtime executes
`int $0x80`; applications use the `io_*` layer.

## Build an image

```sh
./scripts/ironos-sdk.sh image
```

This runs `make uefi` and, when `xorriso` is installed, passes the result to
`scripts/ci-iso.sh` to produce `build/iso/IronOS.iso`.

## Self test

```sh
./scripts/ironos-sdk.sh self-test
```

The self test compiles `examples/hello/hello.c` in a temporary directory and
checks that both the `.apc` file and the `.mexi` package are non-empty.

## C++ applications

`scripts/build-libcxx.sh [outdir]` compiles the libc++ and libc++abi sources
shipped with Zig into `outdir/libironos-cxx.a` (default `build/libcxx`). The
archive depends on the IronOS POSIX C runtime, so link it with the objects
produced for `user/runtime/ironos_native.c` and `user/lib/posix/*.c`:

```sh
./scripts/build-libcxx.sh build/libcxx
zig c++ -std=c++20 -target x86_64-freestanding-none -O1 -fPIC \
    -fno-exceptions -fno-rtti -nostdlib -nostdlib++ \
    -I"$(zig env | sed -n 's/.*"lib_dir": "\(.*\)".*/\1/p')/libcxx/include" \
    -Iinclude -Iinclude/posix -c -o build/app.o app.cpp
zig ld.lld -shared --hash-style=sysv --no-undefined -e _start \
    -o build/app.mexi build/app.o build/sdk-obj/*.o build/libcxx/libironos-cxx.a
```

`tests/cxx_probe.cpp` is the CI reference. It uses `std::string`,
`std::vector`, `std::map`, `std::unordered_map`, `std::unique_ptr` and
`std::shared_ptr`. Exceptions and RTTI are disabled in this configuration:
libc++abi is built without `cxa_personality.cpp` and `private_typeinfo.cpp`.

## CI

`.github/workflows/build.yml` installs QEMU, OVMF, xorriso, mtools and Zig on
an Ubuntu runner, builds the kernel and apps, runs the SDK self test, then
boots the ISO, installer, signed repository, power-loss and desktop tests.
Contributors do not need QEMU or EDK2 on their own machines to run the full
boot matrix.
