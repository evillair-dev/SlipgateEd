# Building SlipgateEd

Windows x64, CMake + MSVC.

## Requirements
- Windows 10 or 11 (x64)
- Visual Studio 2022 or newer with **Desktop development with C++** (MSVC, Windows SDK, C++ CMake tools)
- CMake 3.25 or newer (Visual Studio's bundled CMake is fine)
- [vcpkg](https://github.com/microsoft/vcpkg) for GLEW and GLM

Dear ImGui is vendored in `imgui/` and needs nothing extra.

## Dependencies
The repo has a `vcpkg.json` manifest (glew, glm). With vcpkg's toolchain file, CMake installs both on first configure. Without manifest mode:

```
vcpkg install glew:x64-windows glm:x64-windows
```

## Command line
```
git clone https://github.com/YOUR-USERNAME/SlipgateEd.git
cd SlipgateEd
cmake -B build -A x64 -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

`SlipgateEd.exe`, `glew32.dll` and the `fgds/` folder end up in `build/Release/`.

## Visual Studio
1. File > Open > Folder, pick the `SlipgateEd` folder.
2. Choose the x64 Release configuration.
3. Build > Build All (Ctrl+Shift+B).

New .cpp files are picked up by a glob: after adding one, use Project > Delete Cache and Reconfigure.
