#include "nyan/ig/save_store.hpp"

#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>

namespace nyan::ig {

std::optional<Bytes> MemorySaveStore::read(const std::string& name) const {
    auto it = files_.find(name);
    if (it == files_.end()) return std::nullopt;
    return it->second;
}

bool MemorySaveStore::write(const std::string& name, const Bytes& data) {
    files_[name] = data;
    return true;
}

bool MemorySaveStore::exists(const std::string& name) const { return files_.count(name) != 0; }

bool MemorySaveStore::remove(const std::string& name) { return files_.erase(name) != 0; }

DirectorySaveStore::DirectorySaveStore(std::filesystem::path dir) : dir_(std::move(dir)) {}

std::filesystem::path DirectorySaveStore::pathOf(const std::string& name) const {
    static const std::string kPrefix = "save/";
    if (name.compare(0, kPrefix.size(), kPrefix) != 0) return {};
    const std::string rest = name.substr(kPrefix.size());
    if (rest.empty() || rest == "." || rest == ".." || rest.find_first_of("/\\") != std::string::npos) return {};
    return dir_ / rest;
}

std::optional<Bytes> DirectorySaveStore::read(const std::string& name) const {
    const std::filesystem::path p = pathOf(name);
    if (p.empty()) return std::nullopt;
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return data;
}

bool DirectorySaveStore::write(const std::string& name, const Bytes& data) {
    const std::filesystem::path p = pathOf(name);
    if (p.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    std::filesystem::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::filesystem::rename(tmp, p, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

bool DirectorySaveStore::exists(const std::string& name) const {
    const std::filesystem::path p = pathOf(name);
    std::error_code ec;
    return !p.empty() && std::filesystem::is_regular_file(p, ec);
}

bool DirectorySaveStore::remove(const std::string& name) {
    const std::filesystem::path p = pathOf(name);
    std::error_code ec;
    return !p.empty() && std::filesystem::remove(p, ec);
}

SaveDate hostLocalTime() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    SaveDate d;
    d.year = static_cast<uint16_t>(t.tm_year + 1900);
    d.month = static_cast<uint16_t>(t.tm_mon + 1);
    d.day = static_cast<uint16_t>(t.tm_mday);
    d.hour = static_cast<uint16_t>(t.tm_hour);
    d.minute = static_cast<uint16_t>(t.tm_min);
    d.second = static_cast<uint16_t>(t.tm_sec);
    return d;
}

}  // namespace nyan::ig
