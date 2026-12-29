#pragma once

#include "../core/driver/interfaces/ITransport.h"
#include "../logging/LogManager.h"
#include "Constants.h"
#include "config/AppConfig.h"

#include <vector>

class BootloaderProtocol {
public:
    explicit BootloaderProtocol(ITransport& transportPointer,
        BootloaderConfig config = BootloaderConfig{});

    bool flashFirmware(const std::vector<uint8_t>& firmwareBootloader);

    void setConfig(const BootloaderConfig& c) { config = c; }
    const BootloaderConfig& getConfig() const { return config; }

    void testBootloader() const {
        LOG_INFO("testBootloader called on %p", this);
    }

private:
    ITransport& transport;
    BootloaderConfig config;
    Characteristic bootloaderChar;

    bool discover();

    std::vector<uint8_t> makePacket(uint8_t subCommand,
        const std::vector<uint8_t>& payload) const;
};
