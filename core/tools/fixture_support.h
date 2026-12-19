#pragma once

// File helpers shared by the conformance, differential and benchmark tools.

#include <ashlar/library.h>
#include <ashlar/value.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tools {

bool readFile(const std::string& path, std::string& out);
bool writeFile(const std::string& path, const std::string& content);
bool exists(const std::string& path);
/// Subdirectory names, sorted.
std::vector<std::string> listDirs(const std::string& path);
/// File names in a directory, sorted.
std::vector<std::string> listFiles(const std::string& path);
std::optional<ashlar::Value> readJson(const std::string& path);
/// `a/b` with forward slashes.
std::string join(const std::string& a, const std::string& b);

/// The repository root this build came from (for default paths).
std::string repoRoot();

/// A LibrarySpec with the test implementations a runner supplies (`@Upper`).
std::shared_ptr<ashlar::Library> loadLibrary(const std::string& path, std::string* error = nullptr);

/// Command-line flag value (`--name value`), or `fallback`.
std::string flag(int argc, char** argv, const std::string& name, const std::string& fallback);
bool hasFlag(int argc, char** argv, const std::string& name);

}  // namespace tools
