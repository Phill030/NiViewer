<h1 align="center">NiViewer</h1>
<img width="1920" height="1017" alt="NiViewer_V6474tUHIL" src="https://github.com/user-attachments/assets/2ee9c7a5-d13e-4750-a40e-ddcc843f9abf" />

---

NiViewer is a C++23 / OpenGL 3.3 desktop application for viewing, inspecting, and exporting Gamebryo/NetImmerse `.nif` 3D assets, powered by [NiForge](https://github.com/phill030/NiForge).

## Features

### 3D Viewport & Rendering
- Interactive OpenGL 3.3 viewport with orbit, pan, and zoom camera navigation.
- Frustum culling, render-state sorting, and precomputed transforms for large scenes.
- Toggleable wireframe, vertex colors, textures, shading, Z-up to Y-up rotation, and lighting controls.
- 3D ray picking with wireframe bounding-box highlighting for selected objects and individual meshes.
- Object isolation mode to view a single selected node/object on its own, with automatic camera re-centering.

### Scene Hierarchy & Block Inspection
- Dockable **Scene Hierarchy** tree with tree-connector lines, Font Awesome node-type icons (`NiNode`, `NiMesh`, `NiTriShape`, `NiBillboardNode`, `NiSortAdjustNode`), visibility toggles, and right-click context menus.
- Dockable **Block List** inspector with a dynamic block-type dropdown covering all block types present in the loaded file, warnings for unimplemented block types, live filtering, and right-click raw byte export in HEX format.
- **Texture Preview** panel to inspect all loaded textures in the scene and export individual or all textures to PNG.
- **Zone Explorer** for browsing and loading `.zone` and WAD archive assets.

### Export
- Binary **FBX 7.4** export for the entire loaded `.nif` scene or a single selected object/node, including embedded PNG textures, materials, UV sets, vertex colors, and alpha/blending properties.
- PNG texture export (single texture or batch export).
- Raw block byte dump export as HEX `.txt`.

### Dockable Workspace
- Full Dear ImGui docking layout with closable, resizable, and magnetically dockable panels (**Scene Hierarchy** on the left, **3D Viewport** in the center, **Viewer Controls** and **Textures** on the right, and **Block List** on the bottom).
- Drag-and-drop `.nif` loading directly onto the application window, as well as CLI file path arguments.

## Controls

| Input | Action |
| :--- | :--- |
| Left-click | Select object in the 3D viewport (click empty space to clear selection) |
| Left-drag | Orbit camera |
| Right-click (on object) | Open context menu (Export as `.fbx`, Isolate object, Frame camera, toggle single mesh / whole object) |
| Right-drag | Pan camera |
| Mouse wheel | Zoom camera |
| Drag and drop `.nif` | Load file into the viewer |

## Building from Source

### Prerequisites
- CMake 3.20 or newer
- A C++23-capable compiler (MSVC 2022/2026 recommended on Windows)
- Git (used for submodules and `FetchContent` dependencies)
- OpenGL 3.3 compatible GPU and drivers

### Clone and Build

```bash
git clone --recursive https://github.com/phill030/NiViewer.git
cd NiViewer
cmake -B build -S .
cmake --build build --config Release
```

The compiled executable is placed in `build/bin/` along with the required runtime assets (`fonts/fa-solid-900.ttf` and `NiForge.dll` on Windows).

### Running

```bash
./build/bin/NiViewer [path/to/model.nif]
```

## Dependencies

All external dependencies (except the `NiForge` submodule) are fetched automatically by CMake during configuration:

| Library | Purpose |
| :--- | :--- |
| [NiForge](https://github.com/phill030/NiForge) | `.nif` binary parsing and block definitions (Git submodule) |
| [GLFW 3.4](https://github.com/glfw/glfw) | Windowing and OpenGL context management |
| [GLM 1.0.1](https://github.com/g-truc/glm) | Vector and matrix math |
| [Dear ImGui (docking)](https://github.com/ocornut/imgui) | Dockable user interface |
| [PugiXML 1.14](https://github.com/zeux/pugixml) | XML parsing for zone data |
| [zlib 1.3.2](https://github.com/madler/zlib) | Archive decompression and PNG/FBX deflate streams |
| [Font Awesome 6](https://fontawesome.com/) & [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) | UI icon glyphs |

## Project Structure

```text
NiViewer/
├── CMakeLists.txt
├── external/
│   └── NiForge/                # NIF parser library (submodule)
└── src/
    ├── NiViewer.cpp            # Application entry point, windowing, and ImGui setup
    ├── Core/                   # Camera, Framebuffer, Shader, SceneTypes, Zone
    ├── Rendering/              # OpenGL SceneRenderer, frustum culling, ray picking
    ├── AssetExtraction/        # MeshExtractor, TextureManager, FbxExporter, Zone/WAD readers
    └── UI/
        ├── ViewerUI.*          # DockSpace layout and menu bar
        └── Views/              # Viewport, SceneHierarchy, BlockList, ViewerControls, TexturePreview, ZoneExplorer
```

## License

This project is licensed under [CC BY-NC-SA 4.0](http://creativecommons.org/licenses/by-nc-sa/4.0/?ref=chooser-v1).
