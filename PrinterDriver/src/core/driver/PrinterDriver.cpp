#include "PrinterDriver.h"
#include "config/ConfigIO.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <fstream>
#include <thread>
#include <iterator>

namespace {
    static std::vector<uint8_t> readBinaryFile(const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            return {};
        }
        return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }

    static bool isLikelyMpy(const std::vector<uint8_t>& data) {
        return data.size() >= 3 && data[0] == 'M' && data[1] == 'P' && data[2] == 'Y';
    }
} // namespace

PrinterDriver::PrinterDriver(std::unique_ptr<ITransport> transportPointer, AppConfig appConfig)
    : transport(std::move(transportPointer))
    , config(std::move(appConfig)) {

    bootloaderProtocol = std::make_unique<BootloaderProtocol>(*transport, config.bootloader);
    runtime = std::make_unique<Controller>(*transport, config.controller);
    printerProtocol = std::make_unique<PrinterProtocol>(*transport, config.printerProtocol);

    gLog.setLogCategories(config.logging.categories);

    LOG_INFO("PrinterImplementation created");
}

PrinterDriver::~PrinterDriver() {
    LOG_INFO("PrinterImplementation destroyed");
}

bool PrinterDriver::isLegoHub(const DeviceInfo& device) const {
    if (device.manufacturerData.find(0x0397) != device.manufacturerData.end()) {
        return true;
    }
    const std::string& name = device.name;
    for (const auto& hint : config.driver.legoNameHints) {
        if (name.find(hint) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::vector<DeviceInfo> PrinterDriver::filterAndSortHubs(const std::vector<DeviceInfo>& input, bool legoOnly) const {
    std::vector<DeviceInfo> out;
    out.reserve(input.size());
    for (const auto& device : input) {
        if (!legoOnly || isLegoHub(device)) {
            out.push_back(device);
        }
    }

    std::sort(out.begin(), out.end(), [](const DeviceInfo& a, const DeviceInfo& b) {
        return a.rssi > b.rssi;
    });
    return out;
}

void PrinterDriver::rememberHub(const DeviceInfo& device) {
    if (device.address.empty()) {
        return;
    }

    auto it = std::find_if(recentHubs.begin(), recentHubs.end(), [&](const DeviceInfo& other) {
        return other.address == device.address;
    });

    if (it != recentHubs.end()) {
        *it = device;
        DeviceInfo front = device;
        recentHubs.erase(it);
        recentHubs.insert(recentHubs.begin(), std::move(front));
    }
    else {
        recentHubs.insert(recentHubs.begin(), device);
    }

    if (recentHubs.size() > config.driver.recentHubsLimit) {
        recentHubs.resize(config.driver.recentHubsLimit);
    }
}

std::string PrinterDriver::resolveAddress(const std::string& address) const {
    if (!address.empty()) {
        return address;
    }
    if (!lastKnownAddress.empty()) {
        return lastKnownAddress;
    }
    return {};
}

std::vector<DeviceInfo> PrinterDriver::scan(int timeoutSeconds, bool legoOnly) {
    scanResults.clear();
    LOG_BLUETOOTH("scan(timeoutSeconds=%d, legoOnly=%s)", timeoutSeconds, legoOnly ? "true" : "false");

    if (!transport->startScan(timeoutSeconds)) {
        LOG_ERROR("Failed to start scan");
        return {};
    }

    std::this_thread::sleep_for(std::chrono::seconds(timeoutSeconds));
    transport->stopScan();

    auto rawData = transport->getScanResults();
    scanResults = filterAndSortHubs(rawData, legoOnly);

    LOG_BLUETOOTH("Scan finished, %zu candidate(s)", scanResults.size());
    for (const auto& device : scanResults) {
        LOG_BLUETOOTH("  %s [%s] rssi = %d", device.name.c_str(), device.address.c_str(), device.rssi);
    }
    return scanResults;
}

bool PrinterDriver::connectAuto(int timeoutMs, bool legoOnly) {
    LOG_BLUETOOTH("connectAuto(timeoutMs=%d)", timeoutMs);

    if (transport->isConnected()) {
        LOG_BLUETOOTH("connectAuto: already connected to %s", transport->getConnectedAddress().c_str());
        transport->disconnect();
        return true;
    }

    const int scanSeconds = std::max(1, (timeoutMs + 999) / 1000);
    if (!transport->startScan(scanSeconds)) {
        LOG_ERROR("Failed to start auto-scan");
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::vector<std::string> tried;

    while (std::chrono::steady_clock::now() < deadline) {
        auto current = filterAndSortHubs(transport->getScanResults(), legoOnly);
        if (current.empty() && legoOnly) {
            LOG_BLUETOOTH("connectAuto: no LEGO hubs found, trying all devices");
            current = filterAndSortHubs(transport->getScanResults(), false);
        }

        if (!lastKnownAddress.empty()) {
            auto it = std::find_if(current.begin(), current.end(), [&](const DeviceInfo& d) {
                return d.address == lastKnownAddress;
            });
            if (it != current.end()) {
                transport->stopScan();
                if (connect(it->address)) {
                    return true;
                }
                tried.push_back(it->address);
            }
        }

        for (const auto& device : current) {
            if (std::find(tried.begin(), tried.end(), device.address) != tried.end()) {
                continue;
            }
            transport->stopScan();
            if (connect(device.address)) {
                return true;
            }
            tried.push_back(device.address);
            if (!transport->startScan(scanSeconds)) {
                LOG_ERROR("Failed to restart scan during connectAuto");
                return false;
            }
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    transport->stopScan();
    LOG_ERROR("No hub found");
    return false;
}

bool PrinterDriver::connect(const std::string& address) {
    if (address.empty()) {
        LOG_ERROR("Empty address");
        return false;
    }

    LOG_BLUETOOTH("connect(%s)", address.c_str());

    // Generate transport connection: good for official LEGO firmware too
    if (!transport->connect(address)) {
        LOG_ERROR("Transport connect failed");
        return false;
    }

    connectedAddress = address;
    lastKnownAddress = address;

    // Try remember full info if we saw this device in the last scan
    auto it = std::find_if(scanResults.begin(), scanResults.end(), [&](const DeviceInfo& device) {
        return device.address == address;
    });

    if (it != scanResults.end()) {
        rememberHub(*it);
    }
    else {
        DeviceInfo minimal;
        minimal.address = address;
        minimal.name = address;
        minimal.rssi = 0;
        rememberHub(minimal);
    }

    LOG_INFO("Connected to %s", address.c_str());
    return true;
}

bool PrinterDriver::reconnectLast() {
    if (lastKnownAddress.empty()) {
        LOG_ERROR("No last known hub");
        return false;
    }

    LOG_BLUETOOTH("reconnectLast -> %s", lastKnownAddress.c_str());
    return connect(lastKnownAddress);
}

bool PrinterDriver::disconnect() {
    LOG_BLUETOOTH("disconnect (%s)",transport->getConnectedAddress().c_str());    
    bool result = true;

    if (transport->isConnected()) {
        result = transport->disconnect();
    }

    connectedAddress.clear();
    return result;
}

bool PrinterDriver::isConnected() {
    return transport && transport->isConnected();
}

std::string PrinterDriver::getConnectedAddress() const {
    if (transport && transport->isConnected()) {
        return transport->getConnectedAddress();
    }

    return connectedAddress;
}

std::vector<DeviceInfo> PrinterDriver::getRecentHubs() const {
    return recentHubs;
}

std::vector<DeviceInfo> PrinterDriver::getLastScanResults() const {
    return scanResults;
}

HubMode PrinterDriver::detectHubMode(const std::string& address) {
    if (!transport->isConnected() || transport->getConnectedAddress() != address) {
        return HubMode::Unknown;
    }

    LOG_INFO("detectHubMode (%s)", address.c_str());

    const std::vector<std::string> services = transport->getServices();
    
    LOG_INFO("Services (%zu):", services.size());
    for (const auto& service : services) {
        LOG_INFO("   %s", service.c_str());
    }
    
    const bool hasBootloader = std::find(services.begin(), services.end(), protocol::LWP3_BOOTLOADER_SERVICE_UUID) != services.end();
    const bool hasPybricks = std::find(services.begin(), services.end(), protocol::PYBRICKS_SERVICE_UUID) != services.end();
    const bool hasLwp3Hub = std::find(services.begin(), services.end(), protocol::LWP3_HUB_SERVICE_UUID) != services.end();

    LOG_INFO("Flags: bootloader = %d, pybricks = %d, lwp3hub = %d", hasBootloader, hasPybricks, hasLwp3Hub);

    HubMode result = hasPybricks ? HubMode::PybricksRuntime :
        (hasBootloader ? HubMode::Bootloader :
            (hasLwp3Hub ? HubMode::LegoOfficial : HubMode::Unknown));
    LOG_INFO("detectHubMode result = %d", static_cast<int>(result));

    if (hasPybricks) {
        return HubMode::PybricksRuntime;
    }
    if (hasBootloader) {
        return HubMode::Bootloader;
    }    
    if (hasLwp3Hub) {
        return HubMode::LegoOfficial;
    }

    return HubMode::Unknown;
}

bool PrinterDriver::flashFirmware(const std::string& firmwareBootloaderPath, const std::string& address) {
    const std::string target = resolveAddress(address);
    if (target.empty()) {
        LOG_ERROR("No target address for firmware flash");
        return false;
    }    

    if (!transport->isConnected() || transport->getConnectedAddress() != target) {
        LOG_ERROR("Transport not connected to the target hub. Please connect first");
        return false;
    }

    LOG_BLUETOOTH("flashFirmware: discovering services...");
    auto services = transport->getServices();
    LOG_BLUETOOTH("flashFirmware: service = %zu", services.size());

    for (const auto& service : services) {
        LOG_BLUETOOTH("   service: %s", service.c_str());
    }

    auto mode = detectHubMode(target);
    if (mode != HubMode::Bootloader) {
        LOG_ERROR("Hub is not in bootloader mode. Please restart it with the button to enter bootloader");
        return false;
    }

    LOG_INFO("flashFirmware: %s -> %s", firmwareBootloaderPath.c_str(), target.c_str());

    // firmwareBlobPath should point to firmware.blob produced from firmware.zip

    std::vector<uint8_t> firmware = readBinaryFile(firmwareBootloaderPath);
    if (firmware.empty()) {
        LOG_ERROR("Failed to read firmware file or file is empty: %s", firmwareBootloaderPath.c_str());
        bool disconnectResult = transport->disconnect();
        return false;
    }

    const bool result = bootloaderProtocol->flashFirmware(firmware);

    if (!result) {
        LOG_ERROR("flashFirmware failed");
    }
    else {
        LOG_INFO("flashFirmware succeeded");
    }

    return result;
}

std::vector<uint8_t> createMultiFileBlob(const std::vector<uint8_t>& scriptData, const std::string& moduleName = "__main__") {
    std::vector<uint8_t> blob;

    uint32_t size = static_cast<uint32_t>(scriptData.size());
    for (int i = 0; i < 4; ++i) {
        blob.push_back(static_cast<uint8_t>((size >> (i * 8)) & 0xFF));
    }

    blob.insert(blob.end(), moduleName.begin(), moduleName.end());
    blob.push_back(0x00);

    blob.insert(blob.end(), scriptData.begin(), scriptData.end());

    return blob;
}

bool PrinterDriver::uploadProgram(const std::string& scriptFile, const std::string& address) {
    const std::string target = resolveAddress(address);
    if (target.empty()) {
        LOG_ERROR("No target address for program upload");
        return false;
    }

    if (!transport->isConnected() || transport->getConnectedAddress() != target) {
        LOG_ERROR("Transport not connected to the target hub. Please connect first");
        return false;
    }

    auto mode = detectHubMode(target);
    if (mode != HubMode::PybricksRuntime) {
        LOG_ERROR("Hub is not in Pybricks runtime mode");
        return false;
    }

    LOG_INFO("uploadProgram: %s -> %s", scriptFile.c_str(), target.c_str());

    std::vector<uint8_t> scriptData = readBinaryFile(scriptFile);
    if (scriptData.empty()) {
        LOG_ERROR("Failed to read script file or file is empty: %s", scriptFile.c_str());
        return false;
    }

    std::vector<uint8_t> blob = createMultiFileBlob(scriptData);
    const bool result = printerProtocol->uploadProgram(blob);

    if (!result) {
        LOG_ERROR("uploadProgram failed");
    }
    else {
        LOG_INFO("uploadProgram succeeded");
    }

    return result;
}

bool PrinterDriver::startUserProgram() {
    if (!transport || !transport->isConnected()) {
        if (!lastKnownAddress.empty()) {
            LOG_BLUETOOTH("startUserProgram: connecting to last known address %s", lastKnownAddress.c_str());
            if (!transport->connect(lastKnownAddress)) {
                LOG_ERROR("Failed to connect for startUserProgram");
                return false;
            }
        }
        else {
            LOG_ERROR("No connected hub");
            return false;
        }
    }

    const bool result = printerProtocol->startUserProgram();
    if (!result) {
        LOG_ERROR("startUserProgram failed");
    }

    return result;
}

bool PrinterDriver::stopUserProgram() {
    if (!transport || !transport->isConnected()) {
        LOG_ERROR("No connected hub");
        return false;
    }

    const bool result = printerProtocol->stopUserProgram();
    if (!result) {
        LOG_ERROR("stopUserProgram failed");
    }

    return result;
}

bool PrinterDriver::runtimePing() {
    return false;
}

bool PrinterDriver::connectRuntime(const std::string& address) { 
    LOG_INFO("Starting connectRuntime, address = %s", address.c_str());
    const std::string target = resolveAddress(address);
    if (target.empty()) {
        LOG_ERROR("No target address for runtime connect");
        return false;
    }

    if (!transport->isConnected() || transport->getConnectedAddress() != target) {
        LOG_ERROR("Transport not connected to the target hub. Please connect first");
        return false;
    }

    if (!runtime->connect(target)) {
        LOG_ERROR("connectRuntime failed");
        return false;
    }

    connectedAddress = target;
    lastKnownAddress = target;
    return true;
}

void PrinterDriver::disconnectRuntime() {
    runtime->disconnect();
}

int PrinterDriver::getLogCount() {
    return gLog.getLogCount();
}

void PrinterDriver::clearLog() {
    gLog.clearLog();
}

const char* PrinterDriver::getLogEntry(int index) {
    return gLog.getLogEntry(index);
}

bool PrinterDriver::printerExecuteCode(const char* codePath) {
    LOG_INFO("printerExecuteCode: start executing code");
    return runtime->executeCode(codePath, config.printer);
}

bool PrinterDriver::loadConfig(const std::string& path) {
    AppConfig loaded;
    if (!ConfigIO::load(path, loaded)) return false;
    setConfig(loaded);
    return true;
}

bool PrinterDriver::saveConfig(const std::string& path) const {
    return ConfigIO::save(path, config);
}

void PrinterDriver::setConfig(const AppConfig& c) {
    config = c;
    gLog.setLogCategories(config.logging.categories);
    if (runtime)            runtime->setConfig(config.controller);
    if (bootloaderProtocol) bootloaderProtocol->setConfig(config.bootloader);
    if (printerProtocol)    printerProtocol->setConfig(config.printerProtocol);
}
