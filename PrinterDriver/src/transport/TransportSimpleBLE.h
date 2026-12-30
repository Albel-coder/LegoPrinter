#pragma once

#include "../core/driver/interfaces/ITransport.h"
#include <SimpleBLE/SimpleBLE.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class TransportSimpleBLE : public ITransport {
public:
    TransportSimpleBLE();
    ~TransportSimpleBLE() override;

    // ITransport
    bool startScan(int timeoutSeconds) override;
    void stopScan() override;
    std::vector<DeviceInfo> getScanResults() const override;

    bool connect(const std::string& address) override;
    bool disconnect() override;
    bool isConnected() override;
    std::string getConnectedAddress() const override;

    std::vector<std::string> getServices() const override;
    std::vector<Characteristic> getCharacteristics(const std::string& serviceUuid) const override;

    bool read(const Characteristic& characteristic, std::vector<uint8_t>& out) override;
    bool write(const Characteristic& characteristic, const uint8_t* data, size_t length, bool withResponse) override;
    bool subscribe(const Characteristic& characteristic, DataCallback callback) override;
    bool unsubscribe(const Characteristic& characteristic) override;

    size_t getMaxWriteSize() const override;
    void setConnectionCallback(ConnectionCallback callback) override;

    const char* getName() const override;

private:
    struct CharKey {
        std::string serviceUuid;
        std::string characteristicUuid;

        bool operator<(const CharKey& o) const {
            if (serviceUuid != o.serviceUuid) {
                return serviceUuid < o.serviceUuid;
            }
            return characteristicUuid < o.characteristicUuid;
        }
    };

    bool snapshotPeripheral(SimpleBLE::Peripheral& out) const;
    bool findPeripheralByAddress(const std::string& address, SimpleBLE::Peripheral& out);
    void cacheServicesAndCharacteristics();
    void clearCacheLocked();                            // without a mutex; call while holding stateMutex
    void dispatchNotification(const Characteristic& characteristic, const std::vector<uint8_t>& data);
    void scanWorker(int timeoutSeconds);

    mutable std::mutex stateMutex;

    SimpleBLE::Peripheral peripheral;
    std::string connectedAddress;
    size_t maxWriteSize = 20;

    std::vector<std::string> cachedServices;
    std::map<std::string, std::vector<Characteristic>> cachedCharacteristics;
    std::map<CharKey, DataCallback> subscriptions;

    ConnectionCallback connectionCallback;

    std::vector<DeviceInfo> scanResults;
    std::map<std::string, SimpleBLE::Peripheral> discoveredPeripherals;

    std::atomic<bool> stopScanRequested{ false };
    std::atomic<bool> scanning{ false };
    std::thread scanThread;
    SimpleBLE::Adapter adapter;
};
