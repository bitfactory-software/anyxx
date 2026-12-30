\page debug_visualizer Any++ Debug Visualizer

The **Any++ Debug Visualizer** is a Visual Studio VSIX that displays `anyxx::any_` and `anyxx::any` values with their unerased concrete type.

\warning The visualizer does not work with concrete types declared in anonymous namespaces. Use a named namespace for types that you want to inspect.

## Build and install

### Build from source

1. Open `tools/visualstudio/AnyxxDebugVisualizer/AnyxxDebugVisualizer.sln`.
2. Build the solution in Debug or Release mode.
3. Install the generated VSIX:
   - Debug: `tools/visualstudio/AnyxxDebugVisualizer/vsix/bin/Debug/AnyxxDebugVisualizer.vsix`
   - Release: `tools/visualstudio/AnyxxDebugVisualizer/vsix/bin/Release/AnyxxDebugVisualizer.vsix`
4. Restart Visual Studio after installing or updating the extension.

### Install from GitHub Release

1. Download `AnyxxDebugVisualizer.vsix` from the release assets.
2. (Optional) Verify `SHA256SUMS.txt`:
   - PowerShell: `Get-FileHash .\AnyxxDebugVisualizer.vsix -Algorithm SHA256`
   - Compare the printed hash with the entry in `SHA256SUMS.txt`.
3. Close all Visual Studio instances.
4. Double-click `AnyxxDebugVisualizer.vsix` and complete the VSIX installer.
5. Reopen Visual Studio.

## Usage

- Start debugging and inspect an `anyxx::any_` or `anyxx::any` value.
- The root row shows the Anyxx type with the unerased concrete type.
- Expand `proxy ptr` to inspect the payload pointer.
- Expand `proxy unerased` to inspect the concrete object fields.
- The debugger also retains the native raw view.
<img alt="Any++ Debug Visualizer in VS watch window" src="https://raw.githubusercontent.com/bitfactory-software/anyxx/master/docs/Any%2B%2BDebugVisualizer.jpg" />

## Requirements

Runtime type display requires the selected trait to provide type information in its v-table, for example a typed trait based on `ANY_CLASS_TYPE_INFO`.

The package contains:

- A Concord debugger engine extension (`IDkmCustomVisualizer`)
- A package-provided Natvis registration
- The `AnyxxDebugVisualizer` DLL and debugging symbols

The extension reads the MSVC-decorated RTTI name from the v-table's `type_info_`, undecorates it with `dbghelp.dll`, and asks the C++ expression evaluator to display the erased payload cast to that concrete type.

## Troubleshooting

- If Visual Studio does not show the expected extension instance while installing, rebuild the package and check the manifest's supported Visual Studio target range.
- Restart Visual Studio after replacing or updating an installed version.
- If multiple versions of the extension exist in an Experimental hive, uninstall the older package before installing the current VSIX.
