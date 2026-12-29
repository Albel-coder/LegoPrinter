#pragma once

#include "../core/driver/interfaces/ITransport.h"
#include "gcode/compiler/GCodeCompiler.h"
#include "config/AppConfig.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

class Controller {
public:
    explicit Controller(ITransport& transportPointer, ControllerConfig config = ControllerConfig{});

    bool connect(const std::string& address);
    void disconnect();

    bool isConnected() const;

    bool sendMotionProgram(const MotionProgram& program);
    bool executeCode(const std::string& filename,
        const PrinterConfig& printerConfig = PrinterConfig{});

    void setConfig(const ControllerConfig& c) { config = c; }
    const ControllerConfig& getConfig() const { return config; }

private:
    ITransport& transport;
    ControllerConfig config;

    Characteristic pybricksCommandEvent;
    std::string connectedAddress;

    std::atomic<bool> connected{ false };
    std::atomic<bool> subscribed{ false };

    std::atomic<uint32_t> hubConsumed{ 0 };
    std::atomic<uint32_t> hubCapacity{ 0 };
    std::atomic<bool> hubDone{ false };
    std::atomic<bool> hubFault{ false };
    std::atomic<int64_t> lastHubRxMs{ 0 };

    std::mutex rxMutex;
    std::string rxBuffer;

    bool discover();
    void onData(const uint8_t* data, size_t length);
    void onLine(const std::string& line);
    bool writeWithRetry(const uint8_t* data, size_t length);
};
