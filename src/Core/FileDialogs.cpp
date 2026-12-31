#include "Core/FileDialogs.hpp"
#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

namespace FileDialogs
{

std::string sanitizeFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        }
        else {
            out.push_back(c);
        }
    }
    return out.empty() ? "export" : out;
}

std::string openFile(const char* filter, const char* defExt) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    (void)filter; (void)defExt;
    return "";
#endif
}

std::string saveFbx(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string suggested = sanitizeFilename(defaultName);
    if (suggested.size() < 4 || suggested.substr(suggested.size() - 4) != ".fbx") {
        suggested += ".fbx";
    }
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "FBX Files (*.fbx)\0*.fbx\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "fbx";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".fbx";
#endif
}

std::string savePng(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string stem = fs::path(defaultName).stem().string();
    std::string suggested = sanitizeFilename(stem) + ".png";
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".png";
#endif
}

std::string saveAnim(const std::string& defaultName, bool isGif) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string stem = fs::path(defaultName).stem().string();
    std::string ext = isGif ? ".gif" : ".mp4";
    std::string suggested = sanitizeFilename(stem) + ext;
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = isGif
        ? "Animated GIF (*.gif)\0*.gif\0All Files (*.*)\0*.*\0"
        : "MP4 Video (*.mp4)\0*.mp4\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = isGif ? "gif" : "mp4";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + (isGif ? ".gif" : ".mp4");
#endif
}

std::string saveHex(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string suggested = sanitizeFilename(defaultName) + ".txt";
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "HEX Dump (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".txt";
#endif
}

std::string selectFolder(const char* title) {
#ifdef _WIN32
    BROWSEINFOA bi{};
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (pidl) {
        char pathBuf[MAX_PATH] = "";
        bool ok = SHGetPathFromIDListA(pidl, pathBuf) != FALSE;
        CoTaskMemFree(pidl);
        if (ok) return std::string(pathBuf);
    }
    return "";
#else
    (void)title;
    return ".";
#endif
}

} // namespace FileDialogs
