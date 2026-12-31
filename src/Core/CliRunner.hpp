#pragma once
#include <optional>
#include <string>

namespace CliRunner
{
    // If headless CLI flags are present (e.g. --help, --export-fbx, --export-gif, --export-mp4, --screenshot),
    // executes them and returns the process exit code. Returns std::nullopt to launch the GUI normally.
    std::optional<int> tryRunHeadless(int argc, char** argv, std::string& outInitialGuiFile);
}
