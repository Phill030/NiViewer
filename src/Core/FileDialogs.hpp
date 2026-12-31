#pragma once
#include <string>

namespace FileDialogs
{
    std::string sanitizeFilename(const std::string& name);
    std::string openFile(const char* filter, const char* defExt);
    std::string saveFbx(const std::string& defaultName);
    std::string savePng(const std::string& defaultName);
    std::string saveAnim(const std::string& defaultName, bool isGif);
    std::string saveHex(const std::string& defaultName);
    std::string selectFolder(const char* title);
}
