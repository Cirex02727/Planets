#pragma once

#include <filesystem>

namespace Planets {

class PersistenceValidator {
public:
    static bool RunFullReport(const std::filesystem::path& tempDir = std::filesystem::temp_directory_path());
};

} // namespace Planets
