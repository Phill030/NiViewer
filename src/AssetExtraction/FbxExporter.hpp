#pragma once
#include <glad/gl.h>
#include <string>
#include <vector>
#include "Core/SceneTypes.hpp"

class FbxExporter
{
public:
    static bool exportMeshes(const std::string& outputPath,
                             const std::vector<const RenderableMesh*>& meshes,
                             bool rotateZtoY,
                             bool recenterToOrigin,
                             std::string& outError,
                             size_t* outTexturesExported = nullptr);

    static bool exportTextureToPng(GLuint texId,
                                   const std::string& outputPath,
                                   std::string& outError);
};
