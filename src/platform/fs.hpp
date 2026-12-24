#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::fs {

// Initialize case-insensitive file index rooted at `dataRoot`
// (e.g., "sdmc:/switch/BH2002-NX/data").
void Init(const std::string& dataRoot);

// Resolve a relative path case-insensitively under dataRoot.
// Returns empty string if not found.
std::string Resolve(const std::string& relPath);

// Check if a file exists (case-insensitive under dataRoot).
bool Exists(const std::string& relPath);

// Read an entire file into bytes (case-insensitive under dataRoot).
bool ReadAllBytes(const std::string& relPath, std::vector<uint8_t>& out);

// Read a text file into string (UTF-8).
bool ReadAllText(const std::string& relPath, std::string& out);

// Read an absolute path directly (for saves/ini).
bool ReadAbsBytes(const std::string& absPath, std::vector<uint8_t>& out);
bool WriteAbsBytes(const std::string& absPath, const void* data, size_t size);

const std::string& DataRoot();

} // namespace bh2::fs
