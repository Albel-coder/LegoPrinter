#pragma once

#include "../core/driver/gcode/compiler/GCodeCompiler.h"   // PrinterConfig
#include "../logging/LogManager.h"              // LOG_CATEGORY_ALL

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

struct LoggingConfig {
    // Битовая маска LogCategory. Поддерживаются: "all", "default", "none",
    // hex (0x...), либо список имён через запятую (error, warning, ...).
    uint32_t categories = LOG_CATEGORY_ALL;
};

struct DriverConfig {
    size_t recentHubsLimit = 10;
    // Подстроки имени, по которым устройство считается LEGO-хабом.
    std::vector<std::string> legoNameHints = {
        "LEGO", "Hub", "Technic", "CONTROL", "Boost", "SPIKE", "Move"
    };
};

struct ControllerConfig {
    int writeRetryCount = 50;
    int hubSilenceTimeoutMs = 15000;
};

struct BootloaderConfig {
    size_t   programChunkSize  = 24;
    uint32_t flashStartAddress = 0x800800;   // hex в конфиге
    int      commandTimeoutMs  = 5000;
    int      eraseSettleMs     = 200;
    int      chunkDelayMs      = 2;
    int      programSettleMs   = 200;
    int      startAppSettleMs  = 500;
    int      checksumEveryN    = 10;
};

struct PrinterProtocolConfig {
    int programTimeoutMs  = 30000;
    int metaSettleMs      = 2000;
    int chunkDelayMs      = 200;
    int finalMetaSettleMs = 200;
    int startSettleMs     = 200;
};

struct AppConfig {
    PrinterConfig          printer;
    LoggingConfig          logging;
    DriverConfig           driver;
    ControllerConfig       controller;
    BootloaderConfig       bootloader;
    PrinterProtocolConfig  printerProtocol;
};
