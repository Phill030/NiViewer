#pragma once
#include "Core/SceneTypes.hpp"
#include <string>

class KfLoader
{
public:
    // Loads a Gamebryo .kf file (20.6.0.0 NiSequenceData or 20.3.0.9 NiControllerSequence)
    // and binds its transform tracks to nodes in `scene` by name.
    static bool loadIntoScene(const std::string& kfPath, SceneData& scene, std::string& outError);

    // Restores the .nif's original embedded animation tracks.
    static void restoreEmbeddedTracks(SceneData& scene);
};
