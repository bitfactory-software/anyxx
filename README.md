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

## Visual Studio debugger visualization

Use the **Anyxx Debug Visualizer** VSIX to inspect `anyxx::any_` and `anyxx::any` values in Visual Studio.

### Build and install
- Open `tools/visualstudio/AnyxxDebugVisualizer/AnyxxDebugVisualizer.sln`.
- Build the solution in Debug or Release mode.
- Install the generated VSIX:
  - Debug: `tools/visualstudio/AnyxxDebugVisualizer/vsix/bin/Debug/AnyxxDebugVisualizer.vsix`
  - Release: `tools/visualstudio/AnyxxDebugVisualizer/vsix/bin/Release/AnyxxDebugVisualizer.vsix`
- Restart Visual Studio after installing or updating the extension.

### Usage
- Start debugging and inspect an `anyxx::any_` or `anyxx::any` value.
- The root row shows the Anyxx type with the unerased concrete type.
- Expand `proxy ptr` to inspect the payload pointer.
- Expand `proxy unerased` to inspect the concrete object fields.
- The debugger also retains the native raw view.

### Visualizer package
- The visualizer includes a debugger engine extension (`IDkmCustomVisualizer`) and a package-provided Natvis registration.
- Runtime type display requires the selected trait to provide type information in its v-table (for example typed traits based on `ANY_CLASS_TYPE_INFO`).
- `anyxx::debug::inspect_any(...)` (header `bit_factory/anyxx/any_debug_view.hpp`) also exposes a stable debug view with type-info pointer, payload pointer, and v-table pointer.
- Install by double-clicking the `.vsix`, then in VSIX Installer choose your Visual Studio 2026 instance if prompted and complete the install.
- If no VS instance is shown in VSIX Installer, the package target range/ID does not match your installation; rebuild with updated manifest and retry.
- The extension reads the MSVC decorated RTTI name from the v-table's `type_info_`, undecorates it with `dbghelp.dll`, and asks the C++ expression evaluator to display the erased payload cast to that concrete type.

