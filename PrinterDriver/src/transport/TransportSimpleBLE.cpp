#include "TransportSimpleBLE.h"
#include "../logging/LogManager.h"

#include <algorithm>
#include <chrono>
#include <cctype>

using namespace std::chrono_literals;

TransportSimpleBLE::TransportSimpleBLE() = default;

TransportSimpleBLE::~TransportSimpleBLE() {
    stopScan();
    disconnect();
}

bool TransportSimpleBLE::snapshotPeripheral(SimpleBLE::Peripheral& out) const {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (!peripheral.initialized()) {
        return false;
    }
    out = peripheral;
    return true;
}

bool TransportSimpleBLE::startScan(int timeoutSeconds) {
    stopScan();

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        scanResults.clear();
        discoveredPeripherals.clear();
    }

    stopScanRequested = false;
    scanning = true;
    scanThread = std::thread(&TransportSimpleBLE::scanWorker, this, timeoutSeconds);
    return true;
}

void TransportSimpleBLE::stopScan() {
    stopScanRequested = true;
    if (scanThread.joinable()) {
        scanThread.join();
    }
    scanning = false;
}

std::vector<DeviceInfo> TransportSimpleBLE::getScanResults() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return scanResults;
}

bool TransportSimpleBLE::connect(const std::string& address) {
    if (isConnected()) {
        return true;
    }

    SimpleBLE::Peripheral printerPeripheral;

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto it = discoveredPeripherals.find(address);
        if (it != discoveredPeripherals.end()) {
            printerPeripheral = it->second;
        }
    }

    if (!printerPeripheral.initialized()) {
        if (!findPeripheralByAddress(address, printerPeripheral)) {
            return false;
        }
    }

    try {
        printerPeripheral.connect();
        if (!printerPeripheral.is_connected()) {
            return false;
        }

        const auto mtu = printerPeripheral.mtu();
        LOG_BLUETOOTH("Negotiated MTU = %zu", static_cast<size_t>(mtu));

        {
            std::lock_guard<std::mutex> lock(stateMutex);
            peripheral = printerPeripheral;
            connectedAddress = address;
            maxWriteSize = mtu > 3 ? static_cast<size_t>(mtu) - 3 : 20;
        }
        LOG_BLUETOOTH("maxWriteSize = %zu", maxWriteSize);

        cacheServicesAndCharacteristics();

        ConnectionCallback cb;
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            cb = connectionCallback;
        }
        if (cb) {
            cb(true, address);
        }
        return true;
    }
    catch (const std::exception& ex) {
        LOG_ERROR("TransportSimpleBLE::connect exception: %s", ex.what());
        return false;
    }
    catch (...) {
        return false;
    }
}

bool TransportSimpleBLE::disconnect() {
    LOG_BLUETOOTH("TransportSimpleBLE::disconnect: start");

    SimpleBLE::Peripheral p;
    std::vector<CharKey> keys;
    bool wasConnected = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (peripheral.initialized()) {
            p = peripheral;
            try { 
                wasConnected = p.is_connected(); 
            }
            catch (...) { 
                wasConnected = false; 
            }
        }
        for (const auto& kv : subscriptions) {
            keys.push_back(kv.first);
        }
    }

    if (wasConnected) {
        for (const auto& key : keys) {
            try {
                p.unsubscribe(key.serviceUuid, key.characteristicUuid);
            }
            catch (const std::exception& ex) {
                LOG_ERROR("Exception during unsubscribe: %s", ex.what());
            }
            catch (...) {}
        }
        try {
            LOG_BLUETOOTH("Calling peripheral.disconnect()");
            p.disconnect();
            LOG_BLUETOOTH("peripheral.disconnect() returned");
        }
        catch (const std::exception& ex) {
            LOG_ERROR("Exception during peripheral disconnect: %s", ex.what());
        }
        catch (...) {
            LOG_ERROR("Unknown exception during peripheral disconnect");
        }
    }

    ConnectionCallback cb;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        subscriptions.clear();
        clearCacheLocked();
        connectedAddress.clear();
        peripheral = SimpleBLE::Peripheral();
        cb = connectionCallback;
    }

    if (cb) {
        LOG_BLUETOOTH("Calling connectionCallback(false)");
        cb(false, "");
    }

    LOG_BLUETOOTH("TransportSimpleBLE::disconnect: exit");
    return true;
}

bool TransportSimpleBLE::isConnected() {
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        return false;
    }
    try {
        return p.is_connected();
    }
    catch (...) {
        return false;
    }
}

std::string TransportSimpleBLE::getConnectedAddress() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return connectedAddress;
}

std::vector<std::string> TransportSimpleBLE::getServices() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return cachedServices;
}

std::vector<Characteristic> TransportSimpleBLE::getCharacteristics(const std::string& serviceUUid) const {
    std::lock_guard<std::mutex> lock(stateMutex);
    auto it = cachedCharacteristics.find(serviceUUid);
    if (it != cachedCharacteristics.end()) {
        return it->second;
    }
    return {};
}

bool TransportSimpleBLE::read(const Characteristic& characteristic, std::vector<uint8_t>& out) {
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        return false;
    }
    try {
        if (!p.is_connected()) {
            return false;
        }
        out = p.read(characteristic.serviceUUid, characteristic.characteristicUuid);
        return true;
    }
    catch (...) {
        return false;
    }
}

bool TransportSimpleBLE::write(const Characteristic& characteristic, const uint8_t* data, size_t length, bool withResponse) {
    // write_request blocks for the duration of the response (RTT, tens of ms). Previously, it was
    // executed under stateMutex, and dispatchNotification() would acquire the same mutex—
    // meaning hub notifications were stalled the entire time.
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        LOG_ERROR("TransportSimpleBLE::write: peripheral not connected");
        return false;
    }

    try {
        if (!p.is_connected()) {
            LOG_ERROR("TransportSimpleBLE::write: peripheral not connected");
            return false;
        }
        std::vector<uint8_t> payload(data, data + length);
        if (withResponse) {
            p.write_request(characteristic.serviceUUid, characteristic.characteristicUuid, payload);
        }
        else {
            try {
                p.write_command(characteristic.serviceUUid, characteristic.characteristicUuid, payload);
            }
            catch (const std::exception& ex) {
                LOG_WARNING("write_command exception: %s", ex.what());
                return false;
            }
        }
        return true;
    }
    catch (const std::exception& ex) {
        LOG_ERROR("TransportSimpleBLE::write exception: %s", ex.what());
        return false;
    }
    catch (...) {
        return false;
    }
}

bool TransportSimpleBLE::subscribe(const Characteristic& characteristic, DataCallback callback) {
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        return false;
    }

    try {
        if (!p.is_connected()) {
            return false;
        }
        CharKey key{ characteristic.serviceUUid, characteristic.characteristicUuid };
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            subscriptions[key] = std::move(callback);
        }

        p.notify(characteristic.serviceUUid, characteristic.characteristicUuid,
            [this, characteristic](const std::vector<uint8_t>& data) {
                dispatchNotification(characteristic, data);
        });

        return true;
    }
    catch (...) {
        return false;
    }
}

bool TransportSimpleBLE::unsubscribe(const Characteristic& characteristic) {
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        return false;
    }

    try {
        if (!p.is_connected()) {
            return false;
        }
        CharKey key{ characteristic.serviceUUid, characteristic.characteristicUuid };
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            subscriptions.erase(key);
        }
        p.unsubscribe(characteristic.serviceUUid, characteristic.characteristicUuid);
        return true;
    }
    catch (...) {
        return false;
    }
}

size_t TransportSimpleBLE::getMaxWriteSize() const {
    std::lock_guard<std::mutex> lock(stateMutex);
    return maxWriteSize;
}

void TransportSimpleBLE::setConnectionCallback(ConnectionCallback callback) {
    std::lock_guard<std::mutex> lock(stateMutex);
    connectionCallback = std::move(callback);
}

const char* TransportSimpleBLE::getName() const {
    return "SimpleBLE";
}

void TransportSimpleBLE::scanWorker(int timeoutSeconds) {
    try {
        auto adapters = SimpleBLE::Adapter::get_adapters();
        if (adapters.empty()) {
            scanning = false;
            return;
        }

        LOG_BLUETOOTH("scanWorker: adapters = %zu", adapters.size());

        adapter = adapters[0];

        adapter.set_callback_on_scan_found([this](SimpleBLE::Peripheral scannedPeripheral) {
            DeviceInfo device;
            device.address = scannedPeripheral.address();
            device.name = scannedPeripheral.identifier();
            device.rssi = static_cast<int16_t>(scannedPeripheral.rssi());

            LOG_BLUETOOTH("scan found: name = '%s' address = %s, rssi = %d",
                device.name.c_str(), device.address.c_str(), static_cast<int>(device.rssi));

            for (const auto& md : scannedPeripheral.manufacturer_data()) {
                device.manufacturerData[md.first] = md.second;
            }

            {
                std::lock_guard<std::mutex> lock(stateMutex);
                const std::string address = device.address;
                auto it = std::find_if(scanResults.begin(), scanResults.end(), [&](const DeviceInfo& otherDevice) {
                    return otherDevice.address == address;
                });

                if (it == scanResults.end()) {
                    scanResults.push_back(std::move(device));
                }

                discoveredPeripherals[address] = scannedPeripheral;
            }
        });

        adapter.scan_start();

        const auto start = std::chrono::steady_clock::now();
        while (!stopScanRequested) {
            if (std::chrono::steady_clock::now() - start >= std::chrono::seconds(timeoutSeconds)) {
                break;
            }
            std::this_thread::sleep_for(50ms);
        }

        adapter.scan_stop();
    }
    catch (...) {
        try {
            adapter.scan_stop();
        }
        catch (...) 
        {}
    }

    scanning = false;
}

bool TransportSimpleBLE::findPeripheralByAddress(const std::string& address, SimpleBLE::Peripheral& out) {
    try {
        auto adapters = SimpleBLE::Adapter::get_adapters();
        if (adapters.empty()) {
            return false;
        }

        SimpleBLE::Adapter localAdapter = adapters[0];
        localAdapter.scan_start();
        std::this_thread::sleep_for(2s);
        localAdapter.scan_stop();

        auto peripherals = localAdapter.scan_get_results();
        for (auto& p : peripherals) {
            if (p.address() == address) {
                out = p;
                std::lock_guard<std::mutex> lock(stateMutex);
                adapter = localAdapter;
                return true;
            }
        }
    }
    catch (...) {
        return false;
    }

    return false;
}

void TransportSimpleBLE::cacheServicesAndCharacteristics() {
    SimpleBLE::Peripheral p;
    if (!snapshotPeripheral(p)) {
        return;
    }

    std::vector<std::string> services;
    std::map<std::string, std::vector<Characteristic>> chars;
    try {
        for (auto& service : p.services()) {
            services.push_back(service.uuid());

            std::vector<Characteristic> list;
            for (auto& characteristic : service.characteristics()) {
                list.push_back(Characteristic{ service.uuid(), characteristic.uuid() });
            }
            chars[service.uuid()] = std::move(list);
        }
    }
    catch (...) 
    {}

    std::lock_guard<std::mutex> lock(stateMutex);
    cachedServices = std::move(services);
    cachedCharacteristics = std::move(chars);
}

void TransportSimpleBLE::clearCacheLocked() {
    cachedCharacteristics.clear();
    cachedServices.clear();
}

void TransportSimpleBLE::dispatchNotification(const Characteristic& characteristic, const std::vector<uint8_t>& data) {
    DataCallback callback;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto it = subscriptions.find(CharKey{ characteristic.serviceUUid, characteristic.characteristicUuid });
        if (it != subscriptions.end()) {
            callback = it->second;
        }
    }

    if (callback) {
        callback(characteristic, data.data(), data.size());
    }
}
