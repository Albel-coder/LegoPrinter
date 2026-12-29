#pragma once

#include "AppConfig.h"
#include <string>

// Simple INI-like config.
// [section_name]
// param_name = value
//
// Comments: '#' or ';' at line start. Empty lines ignored.
// Unknown sections/keys ignored. Missing params keep current values.
// UTF-8 BOM tolerated.
class ConfigIO {
public:
    static bool load(const std::string& path, AppConfig& config);
    static bool save(const std::string& path, const AppConfig& config);
};
