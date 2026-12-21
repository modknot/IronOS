# Hello SDK example

Build a standalone `.apc` application and `.mexi` package with the repository
tools:

```sh
./scripts/ironos-sdk.sh build examples/hello/hello.c build/sdk/hello.apc --package
```

The script compiles the native runtime, `io_*` library and the application with
Zig, then packs the installable package through `tools/mexi-pack.c`.
