#pragma once

#include "interfaces/ITransport.h"
#include "../logging/LogManager.h"
#include "../core/driver/protocol/BootloaderProtocol.h"
#include "../core/driver/protocol/PrinterProtocol.h"
#include "../core/driver/Controller.h"
#include "../api/LegoDriverAPI.h"
#include "config/AppConfig.h"

#include <filesystem>
#include <memory>
#include <atomic>
#include <string>
#include <vector>

enum class HubMode {
    Unknown = 0,
    LegoOfficial = 1,
    Bootloader = 2,
    PybricksRuntime = 3,
};

class PrinterDriver {
private:
    std::unique_ptr<ITransport> transport;
    std::unique_ptr<BootloaderProtocol> bootloaderProtocol;
    std::unique_ptr<Controller> runtime;
    std::unique_ptr<PrinterProtocol> printerProtocol;

    AppConfig config;

    std::vector<DeviceInfo> scanResults;
    std::vector<DeviceInfo> recentHubs;

    std::string connectedAddress;
    std::string lastKnownAddress;

public:
    explicit PrinterDriver(std::unique_ptr<ITransport> transportPointer,
        AppConfig appConfig = AppConfig{});
    ~PrinterDriver();

    // scanning / connection
    std::vector<DeviceInfo> scan(int timeoutSeconds = 2, bool legoOnly = true);
    bool connectAuto(int timeoutMs = 5000, bool legoOnly = true);
    bool connect(const std::string& address);
    bool reconnectLast();
    bool disconnect();
    bool isConnected();
    std::string getConnectedAddress() const;

    std::vector<DeviceInfo> getRecentHubs() const;
    std::vector<DeviceInfo> getLastScanResults() const;

    HubMode detectHubMode(const std::string& address);

    bool flashFirmware(const std::string& firmwareBootloaderPath, const std::string& address = "");
    bool uploadProgram(const std::string& scriptFile, const std::string& address = "");

    bool startUserProgram();
    bool stopUserProgram();

    bool runtimePing();

    void testFunction() const {
        LOG_INFO("testFunction called on %p", this);
    }

    void disconnectRuntime();
    bool connectRuntime(const std::string& address);

    // logging
    int getLogCount();
    void clearLog();
    const char* getLogEntry(int index);
    void setLogCategories(uint32_t mask) noexcept;
    uint32_t getLogCategories() const noexcept;

    bool printerExecuteCode(const char* codePath);

    ITransport* getTransport() { return transport.get(); }

    // I/O настроек
    bool loadConfig(const std::string& path);
    bool saveConfig(const std::string& path) const;
    const AppConfig& getConfig() const { return config; }
    void setConfig(const AppConfig& c);

private:
    bool isLegoHub(const DeviceInfo& device) const;

    std::vector<DeviceInfo> filterAndSortHubs(const std::vector<DeviceInfo>& input, bool legoOnly) const;
    void rememberHub(const DeviceInfo& device);
    std::string resolveAddress(const std::string& address) const;
};
