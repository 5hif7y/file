# Portable File Utility (CMake Build)

This repository is a **portable fork** of the original `file` project.

The goal of this fork is to provide a **clean, modern and portable build system**
based on **CMake**, allowing the project to be built easily across multiple
platforms and toolchains.

## Goals

This fork focuses on:

* Multiplatform builds (Linux, Windows, macOS)
* Multiple toolchains (GCC, Clang, MSVC, MinGW)
* Dependency integration (system packages or vcpkg)
* Static builds for portable toolchains
* Embedded `magic.mgc` database support

The intent is to make `file` easier to integrate into:

* portable development environments
* custom toolchains
* build systems
* cross-platform distributions

## Differences from upstream

Main changes include:

* Modern **CMake build system**
* Optional **fully static builds**
* Optional **embedded magic database**
* Improved integration with **vcpkg and system package managers**
* Simplified build workflow for Windows and Linux

## Upstream project

This fork is based on the official project:

https://github.com/file/file

The original documentation and README are preserved in:

```
ORIGINAL-README.md
```

Please refer to that file for detailed information about the
original project, usage, and file format detection capabilities.

## Status

Work in progress. The goal is to maintain compatibility with the
upstream project while improving build portability.

## License

This project follows the same license as the upstream repository.

