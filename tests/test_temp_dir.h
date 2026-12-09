#pragma once

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

namespace fs25vr {

class UniqueTempDir {
public:
    UniqueTempDir() {
        static std::atomic<std::uint64_t> counter{0};
        const std::filesystem::path base = std::filesystem::temp_directory_path();
        std::error_code ec;
        std::filesystem::create_directories(base, ec);
        const DWORD pid = GetCurrentProcessId();
        for (int attempt = 0; attempt < 10000; ++attempt) {
            const std::uint64_t id = counter.fetch_add(1, std::memory_order_relaxed);
            std::filesystem::path candidate =
                base / ("fs25vr_test_" + std::to_string(pid) + "_" + std::to_string(id));
            ec.clear();
            if (std::filesystem::create_directory(candidate, ec) && !ec) {
                m_path = std::move(candidate);
                return;
            }
        }
        m_path = base / ("fs25vr_test_" + std::to_string(pid) + "_" + std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(m_path, ec);
    }

    ~UniqueTempDir() {
        if (!m_path.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(m_path, ignored);
        }
    }

    UniqueTempDir(const UniqueTempDir&) = delete;
    UniqueTempDir& operator=(const UniqueTempDir&) = delete;

    const std::filesystem::path& Path() const { return m_path; }
    std::filesystem::path File(const std::filesystem::path& name) const { return m_path / name; }

private:
    std::filesystem::path m_path;
};

}
