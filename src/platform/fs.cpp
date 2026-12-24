#include "fs.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <unordered_map>

namespace bh2::fs {

static std::string g_root;
static std::unordered_map<std::string, std::string> g_index;

static std::string Normalize(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') c = '/';
        if (c == '/' && !out.empty() && out.back() == '/') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    while (!out.empty() && out.front() == '/') out.erase(out.begin());
    return out;
}

static void ScanDir(const std::string& absDir, const std::string& relPrefix) {
    DIR* dir = opendir(absDir.c_str());
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string absChild = absDir + "/" + name;
        std::string relChild = relPrefix.empty() ? name : (relPrefix + "/" + name);
        struct stat st{};
        if (stat(absChild.c_str(), &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                ScanDir(absChild, relChild);
            } else {
                g_index[Normalize(relChild)] = absChild;
            }
        }
    }
    closedir(dir);
}

void Init(const std::string& dataRoot) {
    g_root = dataRoot;
    while (!g_root.empty() && (g_root.back() == '/' || g_root.back() == '\\'))
        g_root.pop_back();
    g_index.clear();
    ScanDir(g_root, "");
}

std::string Resolve(const std::string& relPath) {
    auto it = g_index.find(Normalize(relPath));
    if (it != g_index.end()) return it->second;
    return {};
}

bool Exists(const std::string& relPath) {
    return !Resolve(relPath).empty();
}

bool ReadAbsBytes(const std::string& absPath, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(absPath.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz < 0) {
        std::fclose(f);
        return false;
    }
    std::fseek(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        size_t got = std::fread(out.data(), 1, static_cast<size_t>(sz), f);
        if (got != static_cast<size_t>(sz)) out.resize(got);
    }
    std::fclose(f);
    return true;
}

bool WriteAbsBytes(const std::string& absPath, const void* data, size_t size) {
    FILE* f = std::fopen(absPath.c_str(), "wb");
    if (!f) return false;
    size_t wrote = (size > 0) ? std::fwrite(data, 1, size, f) : 0;
    std::fclose(f);
    return wrote == size;
}

bool ReadAllBytes(const std::string& relPath, std::vector<uint8_t>& out) {
    std::string p = Resolve(relPath);
    if (p.empty()) return false;
    return ReadAbsBytes(p, out);
}

bool ReadAllText(const std::string& relPath, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!ReadAllBytes(relPath, bytes)) return false;
    size_t off = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        off = 3;
    out.assign(reinterpret_cast<const char*>(bytes.data() + off), bytes.size() - off);
    return true;
}

const std::string& DataRoot() {
    return g_root;
}

} // namespace bh2::fs
