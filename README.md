<h1 align="center">NiViewer</h1>
<img width="1920" height="1017" alt="NiViewer_V6474tUHIL" src="https://github.com/user-attachments/assets/2ee9c7a5-d13e-4750-a40e-ddcc843f9abf" />

---

C++23 / OpenGL 3.3 desktop application and headless CLI for viewing, inspecting, animating, and exporting Gamebryo/NetImmerse `.nif`, `.kf`, `.kfm`, and `.wad` (KIWAD) assets, powered by [NiForge](https://github.com/phill030/NiForge).

## Features

### 3D Viewport & Rendering
- Interactive OpenGL 3.3 viewport with orbit, pan, zoom, and **WASD** (+ `Q`/`E`, `Shift` sprint) camera navigation.
- Quick camera view presets (Front, Back, Left, Right, Top, Bottom), **Turntable** auto-orbit, and object isolation mode.
- Async `.nif` loading with live incremental texture streaming and support for embedded/external textures (including 16-bit RGB565, detail maps, glow maps, and cube maps).
- Scene lighting, clickable **Light** and **Particle Emitter** gizmos with inline floating inspectors, and a **Skeleton / Bone Overlay** with optional bone names.
- **Particle System (`NiPSys` / `NiMeshParticleSystem`)** support with `NiPSysMeshEmitter` target resolution, alpha/additive blending, and playback even on NIFs with no keyframe tracks.
- **Debug** view modes: Lit, Normals, Vertex Colors, UV Checker, Wireframe Overlay, and toggleable bounding box.
- 1:1 PNG screenshot capture (with optional transparent background).

### Animation Timeline & Capture
- Embedded and external `.kf` / `.kfm` animation support via drag-and-drop or the load button, with searchable KFM clip selection.
- Play/Pause, Reset, loop toggle, playback speed, keyframe stepping/snapping, `Sec`/`Frames` toggle, zoom/pan, and `Shift+Drag` loop sub-range on the ruler.
- Track search, type filter pills, `Hide Empty` toggle, and right-click jump to Node Tree or Block List.
- Capture animation clips or a seamless 360° turntable spin as **GIF** (auto-scaled `≤ 640px`, `≤ 15 fps`) or **MP4** (H.264) via `ffmpeg`.

### Scene Hierarchy, Block List & UI
- Split **Scene Hierarchy** with a draggable divider between the Node Tree and Meshes List, middle-truncated labels, inline visibility toggles, type filter pills, and double-click / `Shift+F` camera framing.
- **Block List** inspector with dynamic block-type filtering, `Unimpl` toggle pill, offset column, and raw HEX copy/export (including for `.nif` files loaded from `.wad` archives).
- **WAD Explorer** (streaming, index-only KIWAD reader with on-demand zlib decompression) supporting double-click folder expansion, in-memory `.nif` and texture loading, and drag-and-drop / context-menu `.kf`/`.kfm` loading into the active model.
- **Command Palette (`Ctrl+P`)** to run commands, toggle views, switch fonts, jump to meshes/clips/`#<id>` blocks, open `.nif` files, or browse a `.wad` archive tree with arrow-key navigation and auto-expand/scroll.
- Live runtime **Font** switching (`View → Font`, e.g., Default, Geist, Segoe UI, Cascadia Code, Consolas, Arial), **V-Sync** toggle (`Performance → V-Sync`), and a tabbed **Help & Reference** window.
- **Texture Preview** panel and **Zone Explorer** for browsing `.zone` and WAD archive assets.

### Export & Headless CLI
- Async binary **FBX 7.4** export (scene or selected object) with optional skeleton/skinning (bind pose, no animations), detail textures, lights, recenter, hidden meshes, and companion Blender setup script (`.py`).
- PNG texture export (single or batch) and raw block HEX dumps.
- Headless CLI mode for automated FBX export, PNG screenshots, and GIF/MP4 captures.

## Controls

| Input | Action |
| :--- | :--- |
| Left-click | Select mesh, light gizmo, or particle emitter in the viewport |
| Left-drag / Right-drag / Wheel | Orbit / Pan / Zoom camera |
| `WASD` / `Q` / `E` (`Shift`) | Move camera (`3×` speed with `Shift`) |
| `F` / `Shift+F` / Double-click | Reset scene camera / Frame selected object |
| `R` | Reload textures |
| `Space` / `Home` / `Left` / `Right` | Play/Pause, Reset, or step/snap animation keyframes |
| `Ctrl+P` | Open Command Palette |
| `Esc` | Close palette / clear selection |
| Drag and drop `.nif` / `.kf` / `.kfm` / `.wad` | Load model, animation, or browse WAD archive in Command Palette |

## Building from Source

### Prerequisites
- CMake 3.20 or newer
- A C++23-capable compiler (MSVC 2022/2026 recommended on Windows)
- Git (used for submodules and `FetchContent` dependencies)
- OpenGL 3.3 compatible GPU and drivers
- **Optional:** [`ffmpeg`](https://ffmpeg.org/) on `PATH` (required only for GIF / MP4 capture)

### Clone and Build

```bash
git clone --recursive https://github.com/phill030/NiViewer.git
cd NiViewer
cmake -B build -S .
cmake --build build --config Release
```

The compiled executable is placed in `build/bin/` along with the required runtime assets (`fonts/fa-solid-900.ttf` and `NiForge.dll` on Windows).

### Running & Headless CLI

```bash
# Launch GUI (optionally opening a file)
./build/bin/NiViewer [path/to/model.nif]

# Show all CLI flags
./build/bin/NiViewer --help

# Examples: headless FBX export, transparent screenshot, and turntable MP4
./build/bin/NiViewer -i model.nif --export-fbx out.fbx --blender-script
./build/bin/NiViewer -i model.nif --screenshot thumb.png --transparent --width 1280 --height 720
./build/bin/NiViewer -i model.nif --export-mp4 spin.mp4 --turntable --fps 30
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
    ├── NiViewer.cpp            # Application entry point and main loop
    ├── Core/                   # Camera, Framebuffer, Shader, SceneTypes, AnimCapture, CliRunner, FileDialogs
    ├── Rendering/              # OpenGL SceneRenderer, frustum culling, ray picking, debug views
    ├── AssetExtraction/        # MeshExtractor, TextureManager, FbxExporter, Kf/Kfm loaders, Zone/WAD readers
    └── UI/
        ├── ViewerUI.*          # DockSpace layout, menu bar, Command Palette, Help window
        ├── Theme.*             # Dark slate theme and runtime font loading
        └── Views/              # Viewport, SceneHierarchy, WadExplorer, BlockList, AnimationTimeline, ViewerControls, TexturePreview, ZoneExplorer
```

## License

This project is licensed under [CC BY-NC-SA 4.0](http://creativecommons.org/licenses/by-nc-sa/4.0/?ref=chooser-v1).

<sub>Developed with assistance from Gemini Carbon &amp; Helium.</sub>
