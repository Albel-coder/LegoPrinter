#pragma once

#include "../core/driver/interfaces/ITransport.h"
#include "Constants.h"
#include "config/AppConfig.h"

#include <mutex>
#include <condition_variable>
#include <optional>
#include <vector>

class PrinterProtocol {
public:
    explicit PrinterProtocol(ITransport& transportPointer,
        PrinterProtocolConfig config = PrinterProtocolConfig{});

    bool discover();

    bool uploadProgram(const std::vector<uint8_t>& script);
    bool uploadProgramFromFile(const std::string& filePath);

    bool startUserProgram();
    bool stopUserProgram();
    bool rebootToUpdateMode();

    bool waitForProgramStop(std::chrono::milliseconds timeout = std::chrono::seconds(10));
    bool waitForProgramStart(std::chrono::milliseconds timeout = std::chrono::seconds(10));

    void setConfig(const PrinterProtocolConfig& c) { config = c; }
    const PrinterProtocolConfig& getConfig() const { return config; }

private:
    ITransport& transport;
    PrinterProtocolConfig config;
    Characteristic commandEvent;
    Characteristic capabilities;

    std::mutex responseMutex;
    std::condition_variable responseConditionVariable;
    std::optional<std::vector<uint8_t>> lastResponse;
    bool waitingForResponse = false;
    uint8_t expectedCommand = 0;

    bool sendCommand(protocol::PybricksCommand command,
        const std::vector<uint8_t>& payload = {},
        bool withResponse = true);
};
