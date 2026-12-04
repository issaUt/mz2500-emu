#pragma once
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

class SdlPreferences {
public:
    explicit SdlPreferences(std::filesystem::path path) : path(std::move(path))
    {
        std::ifstream input(this->path);
        std::string line, key, value;
        while (std::getline(input, line)) {
            std::istringstream entry(line);
            if (entry >> key >> std::quoted(value)) values[key] = value;
        }
    }

    std::string get(const std::string& key, std::string fallback = {}) const
    {
        const auto it = values.find(key);
        return it == values.end() ? fallback : it->second;
    }

    void set(const std::string& key, const std::string& value)
    {
        if (get(key, "\n") == value) return;
        values[key] = value;
        dirty = true;
    }

    void erase(const std::string& key)
    {
        if (values.erase(key)) dirty = true;
    }

    bool save()
    {
        if (!dirty) return true;
        auto temp = path;
        temp += ".tmp";
        std::ofstream output(temp, std::ios::trunc);
        for (const auto& entry : values) output << entry.first << ' ' << std::quoted(entry.second) << '\n';
        output.close();
        if (!output) return false;
#ifdef _WIN32
        const bool saved = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        std::error_code error;
        std::filesystem::rename(temp, path, error);
        const bool saved = !error;
#endif
        if (saved) dirty = false;
        return saved;
    }

    bool needs_save() const { return dirty; }

private:
    std::filesystem::path path;
    std::map<std::string, std::string> values;
    bool dirty = false;
};
