cmake_minimum_required (VERSION 3.20)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("NiViewer" VERSION 1.0)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# Add NiForge as a subdirectory
add_subdirectory(external/NiForge)

# Add GLFW
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# Add GLM
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
)
FetchContent_MakeAvailable(glm)

# Add ImGui (docking branch for DockSpace, magnetic docking & TreeNode DrawLinesToNodes)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9b-docking
)
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC glfw opengl32)

# Add PugiXML
FetchContent_Declare(
    pugixml
    GIT_REPOSITORY https://github.com/zeux/pugixml.git
    GIT_TAG        v1.14
)
FetchContent_MakeAvailable(pugixml)

# Add zLib
FetchContent_Declare(
    zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG v1.3.2
)
FetchContent_MakeAvailable(zlib)

# Add IconFontCppHeaders (Font Awesome 6 icon codepoints for Dear ImGui)
FetchContent_Declare(
    iconfontcppheaders
    GIT_REPOSITORY https://github.com/juliettef/IconFontCppHeaders.git
    GIT_TAG main
)
FetchContent_GetProperties(iconfontcppheaders)
if(NOT iconfontcppheaders_POPULATED)
    FetchContent_Populate(iconfontcppheaders)
endif()

# Download Font Awesome 6 Free Solid TTF at configure time
set(FA_FONT_PATH "${CMAKE_BINARY_DIR}/fonts/fa-solid-900.ttf")
if(NOT EXISTS "${FA_FONT_PATH}")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/fonts")
    file(DOWNLOAD
        "https://raw.githubusercontent.com/FortAwesome/Font-Awesome/6.x/webfonts/fa-solid-900.ttf"
        "${FA_FONT_PATH}"
        SHOW_PROGRESS
        TLS_VERIFY ON
    )
endif()

set(HEADER_FILES
    "src/Core/SceneTypes.hpp"
    "src/Core/Camera.hpp"
    "src/Core/Framebuffer.hpp"
    "src/Core/Shader.hpp"
    "src/Core/Zone.hpp"
    "src/Core/FileDialogs.hpp"
    "src/Core/AnimCapture.hpp"
    "src/Core/CliRunner.hpp"

    "src/Rendering/SceneRenderer.hpp"
    "src/Rendering/SceneRendererInternals.hpp"

    "src/UI/WadFileVisuals.hpp"
    "src/UI/ViewerUI.hpp"
    "src/UI/Theme.hpp"
    "src/UI/IViewerWindow.hpp"
    "src/UI/ViewerContext.hpp"
    "src/UI/Views/BlockListView.hpp"
    "src/UI/Views/AnimationTimelineView.hpp"
    "src/UI/Views/SceneHierarchyView.hpp"
    "src/UI/Views/ViewerControlsView.hpp"
    "src/UI/Views/ZoneExplorerView.hpp"
    "src/UI/Views/WadExplorerView.hpp"
    "src/UI/Views/ViewportView.hpp"
    "src/UI/Views/TexturePreviewView.hpp"

    "src/AssetExtraction/MeshExtractor.hpp"
    "src/AssetExtraction/KfmParser.hpp"
    "src/AssetExtraction/KfLoader.hpp"
    "src/AssetExtraction/FbxExporter.hpp"
    "src/AssetExtraction/TextureManager.hpp"
    "src/AssetExtraction/ZoneParser.hpp"
    "src/AssetExtraction/Wad/WadReader.hpp"
)

set(SOURCE_FILES
	"src/NiViewer.cpp"
    "src/glad_impl.cpp"

    "src/Core/Camera.cpp"
    "src/Core/Framebuffer.cpp"
    "src/Core/Shader.cpp"
    "src/Core/FileDialogs.cpp"
    "src/Core/AnimCapture.cpp"
    "src/Core/CliRunner.cpp"

    "src/Rendering/SceneRenderer.cpp"

    "src/UI/ViewerUI.cpp"
    "src/UI/Theme.cpp"
    "src/UI/Views/BlockListView.cpp"
    "src/UI/Views/AnimationTimelineView.cpp"
    "src/UI/Views/SceneHierarchyView.cpp"
    "src/UI/Views/ViewerControlsView.cpp"
    "src/UI/Views/ZoneExplorerView.cpp"
    "src/UI/Views/WadExplorerView.cpp"
    "src/UI/Views/ViewportView.cpp"
    "src/UI/Views/TexturePreviewView.cpp"

    "src/AssetExtraction/MeshExtractor.cpp"
    "src/AssetExtraction/MeshExtractorAnim.cpp"
    "src/AssetExtraction/KfmParser.cpp"
    "src/AssetExtraction/KfLoader.cpp"
    "src/AssetExtraction/FbxExporter.cpp"
    "src/AssetExtraction/TextureManager.cpp"
    "src/AssetExtraction/ZoneParser.cpp"
    "src/AssetExtraction/Wad/WadReader.cpp"
)

add_executable (NiViewer ${SOURCE_FILES} ${HEADER_FILES})
target_include_directories(NiViewer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    "${CMAKE_CURRENT_SOURCE_DIR}/external/NiForge/src"
)

# Link GLFW, GLM, and ImGui to the NiViewer target
target_include_directories(NiViewer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/viewer ${imgui_SOURCE_DIR}/backends ${glfw_SOURCE_DIR}/deps ${iconfontcppheaders_SOURCE_DIR}) # ??
target_link_libraries(NiViewer PRIVATE
    NiForge
    imgui
    glm::glm
    opengl32
    pugixml::pugixml
    ZLIB::ZLIB
)

# Copy DLL and icon font on Windows post-build
if(WIN32)
    set_target_properties(NiViewer PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MSVC)
        target_link_options(NiViewer PRIVATE "/ENTRY:mainCRTStartup")
    endif()
    target_link_libraries(NiViewer PRIVATE comdlg32)
    add_custom_command(TARGET NiViewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:NiForge>
        $<TARGET_FILE_DIR:NiViewer>
    )
    add_custom_command(TARGET NiViewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:NiViewer>/fonts
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FA_FONT_PATH}"
        $<TARGET_FILE_DIR:NiViewer>/fonts/fa-solid-900.ttf
    )
endif()

# TODO: Add tests and install targets if needed.
