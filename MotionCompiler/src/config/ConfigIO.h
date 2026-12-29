#pragma once

#include "../core/MotionCompiler.h"

#include <string>

// Simple INI-like config file I/O.
//
// Format:
//   [module_name]              // snake_case, case-insensitive
//   param_name = value         // snake_case, spaces around '=' are optional
//
// Empty lines and comments (leading '#' or ';') are ignored.
// Unknown sections/keys are ignored (forward-compatible).
// Missing parameters keep their current values.
// UTF-8 BOM at the start of the file is tolerated.
//
// Values:
//   bool       -> true | false | yes | no | 1 | 0
//   int/double -> number (locale-independent)
//   enum       -> lowercase name without prefix (e.g. "multi", "reading")
//   color      -> "r, g, b" with values 0..255
//   optional   -> number, or "none" / empty for std::nullopt
//   string     -> raw text, trimmed on both ends
class ConfigIO {
public:
    // Loads config from file into `config`.
    // Returns false if the file cannot be opened or a value cannot be parsed.
    // On partial failure, some fields may already be updated.
    static bool load(const std::string& path, MotionCompiler::Config& config);

    // Saves the whole config to file.
    // Returns false on I/O error.
    static bool save(const std::string& path, const MotionCompiler::Config& config);
};
