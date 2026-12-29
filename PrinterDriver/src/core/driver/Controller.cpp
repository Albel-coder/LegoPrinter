#include "Controller.h"
#include "protocol/PrinterProtocol.h"
#include "../logging/LogManager.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace {
    int64_t nowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void sleepMs(int ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

Controller::Controller(ITransport& transportPointer, ControllerConfig controllerConfig)
    : transport(transportPointer)
    , config(controllerConfig) {
}

bool Controller::isConnected() const {
    return connected.load();
}

bool Controller::discover() {
    if (!transport.isConnected()) {
        LOG_BLUETOOTH("Runtime discover: transport not connected");
        return false;
    }

    pybricksCommandEvent = {};

    LOG_BLUETOOTH("Runtime discover: checking Pybricks service");

    for (const auto& service : transport.getServices()) {
        if (service == protocol::PYBRICKS_SERVICE_UUID) {
            for (const auto& characteristic : transport.getCharacteristics(service)) {
                if (characteristic.characteristicUuid == protocol::PYBRICKS_COMMAND_EVENT_UUID) {
                    pybricksCommandEvent = characteristic;
                }
            }
        }
    }

    if (pybricksCommandEvent.characteristicUuid.empty()) {
        LOG_ERROR("Runtime discover: Pybricks command/event not found");
        return false;
    }

    LOG_BLUETOOTH("Runtime discover: Pybricks command/event found");
    return true;
}

bool Controller::connect(const std::string& address) {
    LOG_BLUETOOTH("RuntimeSession::connect: transport isConnected=%d, address=%s",
        transport.isConnected(), transport.getConnectedAddress().c_str());

    if (connected) disconnect();

    if (transport.isConnected() && transport.getConnectedAddress() != address) {
        transport.disconnect();
    }

    if (!transport.isConnected()) {
        if (!transport.connect(address)) {
            LOG_ERROR("Runtime connect failed");
            return false;
        }
    }

    if (!discover()) {
        LOG_ERROR("RuntimeSession::connect: discover failed");
        transport.disconnect();
        return false;
    }

    LOG_BLUETOOTH("RuntimeSession::connect: discover OK, subscribing to Pybricks Command/Event %s",
        pybricksCommandEvent.characteristicUuid.c_str());

    const bool ok = transport.subscribe(pybricksCommandEvent,
        [this](const Characteristic&, const uint8_t* data, size_t length) {
            this->onData(data, length);
        });

    if (!ok) {
        LOG_ERROR("Failed to subscribe to Pybricks Command/Event");
        return false;
    }

    subscribed = true;
    connected = true;
    connectedAddress = address;

    LOG_INFO("Runtime connected");
    return true;
}

void Controller::disconnect() {
    LOG_BLUETOOTH("Runtime disconnect");

    const bool wasSubscribed = subscribed.exchange(false);
    connected.store(false);

    try {
        if (wasSubscribed && transport.isConnected() && !pybricksCommandEvent.characteristicUuid.empty()) {
            transport.unsubscribe(pybricksCommandEvent);
        }
    }
    catch (...) {
        LOG_WARNING("Runtime disconnect: unsubscribe failed");
    }

    try {
        if (transport.isConnected()) transport.disconnect();
    }
    catch (...) {
        LOG_WARNING("Runtime disconnect: transport disconnect failed");
    }

    connectedAddress.clear();
    pybricksCommandEvent = {};
}

void Controller::onData(const uint8_t* data, size_t length) {
    if (length < 2 || data[0] != 0x01) return;
    lastHubRxMs.store(nowMs());

    std::lock_guard<std::mutex> lock(rxMutex);
    rxBuffer.append(reinterpret_cast<const char*>(data + 1), length - 1);
    size_t end;
    while ((end = rxBuffer.find('\n')) != std::string::npos) {
        std::string line = rxBuffer.substr(0, end);
        rxBuffer.erase(0, end + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        onLine(line);
    }
}

void Controller::onLine(const std::string& line) {
    unsigned a = 0, b = 0;
    if (std::sscanf(line.c_str(), "A %u", &a) == 1) {
        hubConsumed.store(a);
        return;
    }
    LOG_INFO("Hub: %s", line.c_str());
    if (std::sscanf(line.c_str(), "R %u %u", &a, &b) == 2) hubCapacity.store(b);
    else if (line == "DONE") hubDone.store(true);
    else if (line.rfind("E ", 0) == 0) hubFault.store(true);
}

bool Controller::writeWithRetry(const uint8_t* data, size_t length) {
    for (int attempt = 0; attempt < config.writeRetryCount; ++attempt) {
        if (transport.write(pybricksCommandEvent, data, length, true)) return true;
        if (!transport.isConnected()) return false;
        sleepMs(20);
    }
    return false;
}

bool Controller::sendMotionProgram(const MotionProgram& program) {
    if (!connected || !transport.isConnected() ||
        pybricksCommandEvent.characteristicUuid.empty()) {
        LOG_ERROR("Motion program: not connected");
        return false;
    }

    hubConsumed = 0;
    hubCapacity = 0;
    hubDone = false;
    hubFault = false;
    {
        std::lock_guard<std::mutex> lock(rxMutex);
        rxBuffer.clear();
    }

    uint8_t start[11] = { PYBRICKS_WRITE_STDIN, CMD_START, STREAM_VERSION };
    std::memcpy(start + 3, &program.zUpAngle, 2);
    std::memcpy(start + 5, &program.zDownAngle, 2);
    std::memcpy(start + 7, &program.startThreshold, 2);
    std::memcpy(start + 9, &program.syncTolerance, 2);
    if (!writeWithRetry(start, sizeof(start))) return false;

    for (int i = 0; i < 300 && hubCapacity == 0; ++i) sleepMs(10);
    if (hubCapacity == 0) {
        LOG_ERROR("Hub did not answer START (is the new main.py running?)");
        return false;
    }

    const size_t packetLimit = std::min(transport.getMaxWriteSize(), MAX_BLE_PACKET_SIZE);
    if (packetLimit < 6) return false;
    const size_t perPacket = std::min<size_t>((packetLimit - 4) / 2, 71);
    const size_t total = program.stream.size() / 2;

    size_t sent = 0;
    uint8_t seq = 0;
    std::vector<uint8_t> packet;
    lastHubRxMs.store(nowMs());

    while (!hubDone) {
        if (hubFault) return false;
        if (!connected || !transport.isConnected()) {
            LOG_ERROR("Motion TX aborted: connection lost");
            return false;
        }
        if (nowMs() - lastHubRxMs > config.hubSilenceTimeoutMs) {
            LOG_ERROR("Motion TX aborted: hub is silent");
            return false;
        }

        const size_t count = std::min(perPacket, total - sent);
        const size_t inFlight = sent - hubConsumed.load();
        if (count == 0 || inFlight + count > hubCapacity) {
            sleepMs(10);
            continue;
        }

        packet = { PYBRICKS_WRITE_STDIN, CMD_DATA, seq, static_cast<uint8_t>(count) };
        packet.insert(packet.end(),
            program.stream.begin() + sent * 2,
            program.stream.begin() + (sent + count) * 2);
        if (!writeWithRetry(packet.data(), packet.size())) {
            LOG_ERROR("Failed to send data at record %zu", sent);
            return false;
        }
        sent += count;
        ++seq;
    }

    LOG_INFO("Print finished: %zu records", total);
    return true;
}

bool Controller::executeCode(const std::string& filename, const PrinterConfig& printerConfig) {
    GCodeCompiler compiler(printerConfig);
    MotionProgram program;
    if (!compiler.compile(filename, program)) {
        LOG_ERROR("Failed to compile g-code: %s", filename.c_str());
        return false;
    }
    return sendMotionProgram(program);
}
