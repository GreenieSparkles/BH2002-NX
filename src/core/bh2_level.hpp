#pragma once
#include "bh2_types.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::core {

class Bh2Scanner {
public:
    explicit Bh2Scanner(const std::vector<uint8_t>& data) : m_data(data), m_pos(0) {}
    bool Eof() const { return m_pos >= m_data.size(); }

    std::string Word();
    bool Int(int& value);
    int Int();
    bool Float(float& value);
    float Float();

private:
    static bool IsSpace(uint8_t b) {
        return b == ' ' || b == '\t' || b == '\n' || b == '\r' || b == '\v' || b == '\f';
    }
    void SkipSpace() {
        while (m_pos < m_data.size() && IsSpace(m_data[m_pos])) ++m_pos;
    }

    const std::vector<uint8_t>& m_data;
    size_t m_pos = 0;
};

bool ParseLevelFile(const std::string& name, const std::vector<uint8_t>& bytes,
                    std::vector<LevelCommand>& out, std::string& error);

} // namespace bh2::core
