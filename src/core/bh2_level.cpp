#include "bh2_level.hpp"
#include <cstdlib>
#include <cstring>

namespace bh2::core {

std::string Bh2Scanner::Word() {
    SkipSpace();
    if (m_pos >= m_data.size()) return {};
    size_t start = m_pos;
    while (m_pos < m_data.size() && !IsSpace(m_data[m_pos])) ++m_pos;
    return std::string(reinterpret_cast<const char*>(m_data.data() + start), m_pos - start);
}

bool Bh2Scanner::Int(int& value) {
    SkipSpace();
    size_t i = m_pos;
    bool neg = false;
    if (i < m_data.size() && (m_data[i] == '+' || m_data[i] == '-')) {
        neg = (m_data[i] == '-');
        ++i;
    }
    size_t digits = i;
    int64_t acc = 0;
    while (i < m_data.size() && m_data[i] >= '0' && m_data[i] <= '9') {
        acc = acc * 10 + (m_data[i] - '0');
        if (acc > 0xFFFFFFFFLL) acc = 0xFFFFFFFFLL;
        ++i;
    }
    if (i == digits) return false;
    m_pos = i;
    value = static_cast<int>(neg ? -acc : acc);
    return true;
}

int Bh2Scanner::Int() {
    int v = 0;
    Int(v);
    return v;
}

bool Bh2Scanner::Float(float& value) {
    SkipSpace();
    size_t start = m_pos;
    size_t i = m_pos;
    if (i < m_data.size() && (m_data[i] == '+' || m_data[i] == '-')) ++i;
    size_t digits = i;
    while (i < m_data.size() && m_data[i] >= '0' && m_data[i] <= '9') ++i;
    if (i < m_data.size() && m_data[i] == '.') {
        ++i;
        while (i < m_data.size() && m_data[i] >= '0' && m_data[i] <= '9') ++i;
    }
    if (i == digits || (i == digits + 1 && m_data[digits] == '.')) return false;
    if (i < m_data.size() && (m_data[i] == 'e' || m_data[i] == 'E')) {
        size_t e = i + 1;
        if (e < m_data.size() && (m_data[e] == '+' || m_data[e] == '-')) ++e;
        size_t ed = e;
        while (e < m_data.size() && m_data[e] >= '0' && m_data[e] <= '9') ++e;
        if (e > ed) i = e;
    }
    std::string tok(reinterpret_cast<const char*>(m_data.data() + start), i - start);
    value = static_cast<float>(std::strtod(tok.c_str(), nullptr));
    m_pos = i;
    return true;
}

float Bh2Scanner::Float() {
    float v = 0.0f;
    Float(v);
    return v;
}

static bool ReadGroup(const std::string& type, const std::string& level, int& first, int& count) {
    if (type == "TANK")   { first = 37;  count = 12; return true; }
    if (type == "APC1")   { first = 73;  count = 4;  return true; }
    if (type == "APC2")   { first = 77;  count = 4;  return true; }
    if (type == "APC3")   { first = 81;  count = (level == "Level_32") ? 11 : 4; return true; }
    if (type == "JET")    { first = 117; count = 16; return true; }
    if (type == "BOMBER") { first = 133; count = 9;  return true; }
    if (type == "COBRA")  { first = 142; count = (level == "Level_79") ? 13 : 12; return true; }
    if (type == "CH53")   { first = 178; count = 8;  return true; }
    if (type == "C130")   { first = 210; count = 8;  return true; }
    return false;
}

static std::string StripComments(const std::vector<uint8_t>& bytes) {
    size_t off = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        off = 3;
    std::string out;
    out.reserve(bytes.size() - off);
    size_t n = bytes.size();
    for (size_t i = off; i < n; ) {
        if (i + 1 < n && bytes[i] == '/' && bytes[i + 1] == '/') {
            i += 2;
            while (i < n && bytes[i] != '\n' && bytes[i] != '\r') ++i;
        } else if (i + 1 < n && bytes[i] == '/' && bytes[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(bytes[i] == '*' && bytes[i + 1] == '/')) ++i;
            if (i + 1 < n) i += 2;
            out.push_back(' ');
        } else {
            out.push_back(static_cast<char>(bytes[i++]));
        }
    }
    return out;
}

bool ParseLevelFile(const std::string& name, const std::vector<uint8_t>& bytes,
                    std::vector<LevelCommand>& out, std::string& error) {
    out.clear();
    if (bytes.size() > 1048576) {
        error = "Mission file is too large.";
        return false;
    }
    std::string clean = StripComments(bytes);
    std::vector<std::string> tokens;
    size_t i = 0, n = clean.size();
    while (i < n) {
        while (i < n && (clean[i] == ' ' || clean[i] == '\t' || clean[i] == '\r' || clean[i] == '\n' || clean[i] == '\v' || clean[i] == '\f')) ++i;
        if (i >= n) break;
        size_t s = i;
        while (i < n && !(clean[i] == ' ' || clean[i] == '\t' || clean[i] == '\r' || clean[i] == '\n' || clean[i] == '\v' || clean[i] == '\f')) ++i;
        tokens.push_back(clean.substr(s, i - s));
    }

    size_t pos = 0;
    int remGroup = -1;
    bool hasAmmo = false, hasAggr = false;

    while (pos < tokens.size()) {
        const std::string& cmd = tokens[pos++];
        int argc = 0;
        if (cmd == "End") {
            if (!hasAmmo || !hasAggr) {
                error = "Ammo and Aggression are required.";
                return false;
            }
            return true;
        } else if (cmd == "Object") {
            if (pos >= tokens.size()) { error = "Object missing type."; return false; }
            int first = 0, count = 0;
            if (!ReadGroup(tokens[pos++], name, first, count)) {
                error = "Unknown mission object type.";
                return false;
            }
            remGroup = count - 1;
            out.push_back({cmd, {first}});
            continue;
        } else if (cmd == "ObjectInc") {
            if (remGroup <= 0) { error = "ObjectInc exceeds group."; return false; }
            --remGroup;
            argc = 0;
        } else if (cmd == "passes" || cmd == "mdrop" || cmd == "pdrop" || cmd == "adrop" ||
                   cmd == "hdrop" || cmd == "Delay" || cmd == "troops1" || cmd == "troops2") {
            if (remGroup < 0) { error = cmd + " requires Object."; return false; }
            argc = 1;
            if (name == "Level_13" && cmd == "mdrop" && pos < tokens.size() && tokens[pos] == "passes") {
                argc = 0;
            }
        } else if (cmd == "Ammo") {
            hasAmmo = true;
            argc = 4;
        } else if (cmd == "Aggression") {
            hasAggr = true;
            argc = 4;
        } else if (cmd == "troops" || cmd == "pasess" || cmd == "troops3" || cmd == "troops4" || cmd == "troops5") {
            argc = 1;
        } else if (cmd == "Far" || cmd == "far" || cmd == "AltGun" || cmd == "Spotlight" ||
                   cmd == "alternate" || cmd == "Crosshair" || cmd == "North" || cmd == "South" ||
                   cmd == "AltGun2" || cmd == "Bombers" || cmd == "Daytime" || cmd == "East" ||
                   cmd == "West" || cmd == "Nightime") {
            argc = 0;
        } else {
            error = "Unknown mission command: " + cmd;
            return false;
        }

        LevelCommand lc;
        lc.name = cmd;
        lc.args.resize(argc, 0);
        for (int a = 0; a < argc; ++a) {
            if (pos >= tokens.size()) { error = cmd + " missing arg."; return false; }
            char* endp = nullptr;
            long val = std::strtol(tokens[pos++].c_str(), &endp, 10);
            if (!endp || *endp != '\0') { error = cmd + " invalid int."; return false; }
            lc.args[a] = static_cast<int>(val);
        }
        out.push_back(std::move(lc));
    }

    error = "Missing End.";
    return false;
}

} // namespace bh2::core
