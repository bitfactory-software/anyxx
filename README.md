<!--
// The MIT License (MIT)
//
// Copyright (c) 2026 Bit Factory Software GmbH
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// -->
[![MIT Licence](http://img.shields.io/badge/license-MIT-blue.svg)](https://opensource.org/license/mit)
[![CI](https://github.com/bitfactory-software/anyxx/actions/workflows/ci.yml/badge.svg)](https://github.com/bitfactory-software/anyxx/actions/workflows/ci.yml)
[![Static Badge](https://img.shields.io/badge/docs-Any%2B%2B-blue)](https://www.alexweb.io/anyxx/)

<img width="600" alt="Any++logo-small" src="docs/any++img.jpg" align="center"/>

**Any++** enhances the well-known *boost::any* and *std::any* with:

- **Flexible choice of underlying storage mechanisms**
  - Type-erased
  - Concrete
  - Variant
- **Extensibility**
  - Ability to add functions and operators using Rust-like **traits** (including templates)
  - Support for **open (multi-)dispatch**
  - Runtime support for **downcasts and cross-casts**

To allow easy **separation of concerns**, the library adds utilities for:
- Factories
- Hooks
- Load-time extendable members

The performance of **dynamic dispatch is on par with virtual functions**. 

The combination of static and dynamic dispatch enables 
- a hybrid usage of `std::variant` and **type erasure** to balance performance and coupling.
- C++0x-like concept maps for static and dynamic customization points and default behavior.

## Docs and Online Examples 

are available at [https://www.alexweb.io/anyxx/](https://www.alexweb.io/anyxx/)

## Visual Studio debugger visualization (Natvis)

This repository includes `anyxx.natvis` to show the erased runtime type for `anyxx::any_` and `anyxx::any` in the MSVC debugger.

### Usage
- If you open this repository as a CMake project in Visual Studio, keep `anyxx.natvis` in the workspace root (next to `CMakeLists.txt`).
- Start debugging and inspect an `anyxx::any_` or `anyxx::any` value.
- The debugger shows runtime type information from `v_table->type_info_` (without calling methods in Natvis).
- If Natvis is not picked up automatically, copy `anyxx.natvis` to your Visual Studio visualizers folder (for example `%USERPROFILE%\Documents\Visual Studio 2026\Visualizers`).

### Note
- Runtime type display is available when the selected trait provides type information in its v-table (for example typed traits based on `ANY_CLASS_TYPE_INFO`).
- For debugger extensions, `anyxx::debug::inspect_any(...)` (header `bit_factory/anyxx/any_debug_view.hpp`) exposes a stable debug view with type-info pointer, payload pointer, and v-table pointer.

### Concord custom visualizer scaffold
- A first custom visualizer scaffold is available in `tools/visualstudio/AnyxxCustomVisualizer`.
- It includes a debugger engine extension (IDkmCustomVisualizer), Natvis registration and VSIX packaging.
- Build output VSIX: `tools/visualstudio/AnyxxCustomVisualizer/vsix/bin/Release/AnyxxCustomVisualizer.vsix`.
- Install by double-clicking the `.vsix`, then in VSIX Installer choose your Visual Studio 2026 instance if prompted and complete the install.
- If no VS instance is shown in VSIX Installer, the package target range/ID does not match your installation; rebuild with updated manifest and retry.
- The extension reads the MSVC decorated RTTI name from the v-table's `type_info_`, undecorates it with `dbghelp.dll`, and asks the C++ expression evaluator to display the erased payload cast to that concrete type.

