#include "fixture_support.h"

#include <ashlar/json.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace tools {

namespace fs = std::filesystem;

bool readFile(const std::string& path, std::string& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

bool writeFile(const std::string& path, const std::string& content) {
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(content.data(), 1, content.size(), f) == content.size();
    std::fclose(f);
    return ok;
}

bool exists(const std::string& path) {
    std::error_code ec;
    return fs::exists(fs::path(path), ec);
}

namespace {
std::vector<std::string> list(const std::string& path, bool dirs) {
    std::vector<std::string> out;
    std::error_code ec;
    fs::directory_iterator it(fs::path(path), ec);
    if (ec) return out;
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        std::error_code typeEc;
        if (it->is_directory(typeEc) == dirs) out.push_back(it->path().filename().generic_string());
    }
    std::sort(out.begin(), out.end());
    return out;
}
}  // namespace

std::vector<std::string> listDirs(const std::string& path) { return list(path, true); }
std::vector<std::string> listFiles(const std::string& path) { return list(path, false); }

std::optional<ashlar::Value> readJson(const std::string& path) {
    std::string text;
    if (!readFile(path, text)) return std::nullopt;
    return ashlar::json::parse(text);
}

std::string join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    return a.back() == '/' || a.back() == '\\' ? a + b : a + "/" + b;
}

std::string repoRoot() {
#ifdef ASHLAR_REPO_ROOT
    return ASHLAR_REPO_ROOT;
#else
    return "..";
#endif
}

std::shared_ptr<ashlar::Library> loadLibrary(const std::string& path, std::string* error) {
    std::string text;
    if (!readFile(path, text)) {
        if (error) *error = "cannot read " + path;
        return nullptr;
    }
    ashlar::Library::LoadResult loaded = ashlar::Library::fromSpecJson(text);
    if (!loaded.library) {
        if (error) *error = loaded.error;
        return nullptr;
    }
    // The fixtures' library declares @Upper(text) without an implementation; a runner supplies it.
    if (loaded.library->functionSchema("Upper")) {
        loaded.library->setFunction("Upper", [](const ashlar::Object& args) {
            const ashlar::Value* text = args.find("text");
            std::string s = text && !text->isNull() ? (text->isString() ? text->asString() : ashlar::json::write(*text)) : "";
            for (char& c : s) c = static_cast<char>((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
            return ashlar::FunctionResult::success(ashlar::Value(std::move(s)));
        });
    }
    return loaded.library;
}

std::string flag(int argc, char** argv, const std::string& name, const std::string& fallback) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (name == argv[i]) return argv[i + 1];
    }
    return fallback;
}

bool hasFlag(int argc, char** argv, const std::string& name) {
    for (int i = 1; i < argc; ++i) {
        if (name == argv[i]) return true;
    }
    return false;
}

}  // namespace tools
