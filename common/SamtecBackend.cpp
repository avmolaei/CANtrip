#include "SamtecBackend.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <deque>
#include <thread>

#include <windows.h>
#include <setupapi.h>
#include <winusb.h>

#include "SamtecProtocol.h"

namespace cantrip {

namespace {

// Device interface GUID set by samtec's WinUSB driver package
// (samtec_interface_libusb.inf), read from the device's registry entry.
const GUID kHsPlusInterfaceGuid = {0xB0767DC4, 0x0572, 0x442E, {0xB5, 0x18, 0xD1, 0x42, 0x09, 0x78, 0xF7, 0x7C}};

constexpr UCHAR kEndpointOut = 0x02;
constexpr UCHAR kEndpointIn = 0x82;

std::string windowsError(const char* what) {
    return std::string(what) + " failed (Windows error " + std::to_string(GetLastError()) + ")";
}

// The serial number in a device path like \\?\usb#vid_0f6f&pid_091a#56882#{guid},
// or 0 when the path isn't an HS+.
uint64_t serialFromPath(std::string path) {
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const size_t pid = path.find("vid_0f6f&pid_091a");
    if (pid == std::string::npos) return 0;
    const size_t a = path.find('#', pid);
    const size_t b = a == std::string::npos ? a : path.find('#', a + 1);
    if (b == std::string::npos) return 0;
    try {
        return std::stoull(path.substr(a + 1, b - a - 1));
    } catch (...) {
        return 0;
    }
}

struct FoundDevice {
    uint64_t serial;
    std::string path;
};

std::vector<FoundDevice> findDevices() {
    std::vector<FoundDevice> found;
    HDEVINFO set = SetupDiGetClassDevsA(&kHsPlusInterfaceGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return found;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &kHsPlusInterfaceGuid, i, &iface); ++i) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailA(set, &iface, nullptr, 0, &needed, nullptr);
        if (needed == 0) continue;
        std::vector<uint8_t> buf(needed);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_A*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (!SetupDiGetDeviceInterfaceDetailA(set, &iface, detail, needed, nullptr, nullptr)) continue;
        if (uint64_t serial = serialFromPath(detail->DevicePath)) found.push_back({serial, detail->DevicePath});
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

} // namespace

// One open box. Every command is a strict request/answer pair on the bulk
// pipes, so a Port isn't thread safe; CANtrip drives a channel from one
// thread.
struct SamtecBackend::Port {
    HANDLE file = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE usb = nullptr;
    uint8_t seq = 0;
    std::deque<CanFrame> rx;
    uint64_t clockUs = 0;  // running sum of the boxes' event time deltas
    std::chrono::steady_clock::time_point lastPoll{};

    ~Port() {
        if (usb) WinUsb_Free(usb);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }

    bool open(const std::string& path, std::string* error) {
        file = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            if (error) {
                *error = GetLastError() == ERROR_ACCESS_DENIED
                    ? "The HS+ is in use by another program (samtec's tools, or another CANtrip capture)."
                    : windowsError("Opening the HS+");
            }
            return false;
        }
        if (!WinUsb_Initialize(file, &usb)) {
            if (error) *error = windowsError("WinUsb_Initialize");
            return false;
        }
        ULONG timeoutMs = 1000;
        WinUsb_SetPipePolicy(usb, kEndpointIn, PIPE_TRANSFER_TIMEOUT, sizeof(timeoutMs), &timeoutMs);
        WinUsb_SetPipePolicy(usb, kEndpointOut, PIPE_TRANSFER_TIMEOUT, sizeof(timeoutMs), &timeoutMs);
        WinUsb_FlushPipe(usb, kEndpointIn);
        return true;
    }

    // Sends one command and reads its answer (without the 3-byte header).
    // Answers can span several USB packets, so reading goes on until the
    // length in the header is covered.
    bool transact(const std::vector<uint8_t>& body, std::vector<uint8_t>* answer, std::string* error) {
        const std::vector<uint8_t> msg = samtec::frameCommand(body);
        ULONG written = 0;
        if (!WinUsb_WritePipe(usb, kEndpointOut, const_cast<UCHAR*>(msg.data()), ULONG(msg.size()), &written, nullptr)) {
            if (error) *error = windowsError("Writing to the HS+");
            return false;
        }
        std::vector<uint8_t> buf;
        uint8_t chunk[8192];
        for (;;) {
            ULONG got = 0;
            if (!WinUsb_ReadPipe(usb, kEndpointIn, chunk, sizeof(chunk), &got, nullptr)) {
                if (error) *error = windowsError("Reading from the HS+");
                return false;
            }
            buf.insert(buf.end(), chunk, chunk + got);
            const size_t want = samtec::answerSize(buf);
            if (want && buf.size() >= want) {
                if (answer) answer->assign(buf.begin() + 3, buf.begin() + want);
                return true;
            }
        }
    }

    // Queues received frames from a poll or transmit answer. Returns
    // whether the answer held any data record at all, and sets *started
    // when it held the box's "driver running" status.
    bool take(const std::vector<uint8_t>& answer, bool* started = nullptr) {
        bool anyData = false;
        for (const samtec::Event& ev : samtec::parseEvents(answer)) {
            if (ev.type == samtec::kEventStatus && started) *started = true;
            if (ev.type != samtec::kEventData) continue;
            anyData = true;
            clockUs += ev.deltaUs;
            if (ev.subtype != samtec::kSubReceived) continue; // echo of our own transmit
            CanFrame frame = ev.frame;
            if (frame.error) {
                frame.id = CanErr::kProt;
                std::memset(frame.data, 0, sizeof(frame.data));
            }
            frame.timestampUs = clockUs;
            rx.push_back(frame);
        }
        return anyData;
    }

    bool poll(std::vector<uint8_t>* answer, std::string* error) {
        return transact(samtec::pollCommand(seq++), answer, error);
    }
};

SamtecBackend::SamtecBackend() = default;

std::unique_ptr<SamtecBackend> SamtecBackend::load(std::string* /*error*/) {
    return std::unique_ptr<SamtecBackend>(new SamtecBackend());
}

SamtecBackend::~SamtecBackend() {
    while (!ports_.empty()) uninitialize(ports_.begin()->first);
}

std::vector<CanChannelInfo> SamtecBackend::enumerateChannels() const {
    std::vector<CanChannelInfo> channels;
    for (const FoundDevice& d : findDevices()) {
        channels.push_back({d.serial, "HS+ Interface " + std::to_string(d.serial) + " CAN 1", true});
    }
    return channels;
}

SamtecBackend::Port* SamtecBackend::find(uint64_t channelId, std::string* error) {
    auto it = ports_.find(channelId);
    if (it == ports_.end()) {
        if (error) *error = "channel not initialized";
        return nullptr;
    }
    return it->second.get();
}

bool SamtecBackend::initialize(uint64_t channelId, const CanBitrateConfig& config,
                               bool /*requestOwnership*/, std::string* error) {
    // requestOwnership has no meaning here: the box serves one program at
    // a time, and that program always configures it.
    if (config.fd) {
        if (error) *error = "The samtec HS+ does not support CAN FD. Use classic CAN on this channel.";
        return false;
    }
    uninitialize(channelId);

    std::string path;
    for (const FoundDevice& d : findDevices()) {
        if (d.serial == channelId) path = d.path;
    }
    if (path.empty()) {
        if (error) *error = "HS+ " + std::to_string(channelId) + " is not plugged in.";
        return false;
    }

    auto port = std::make_unique<Port>();
    if (!port->open(path, error)) return false;

    std::vector<uint8_t> answer;
    if (!port->transact({samtec::kCmdIdentify}, &answer, error)) return false;
    const std::string firmware = samtec::firmwareName(answer);
    if (firmware != samtec::kFirmwareName) {
        if (error) {
            *error = "HS+ " + std::to_string(channelId) + " runs firmware \"" + firmware + "\", not samtec's \"" +
                     samtec::kFirmwareName + "\". Open the box once in samtec's own tools (samDiaX test "
                     "program, CAN, Bus direct), which install it, then try again.";
        }
        return false;
    }

    // Setup, in the order samtec's software sends it.
    if (!port->transact({samtec::kCmdDriverLevel, 0x04, 0x05}, nullptr, error) ||
        !port->transact(samtec::keyParametersCommand(), nullptr, error) ||
        !port->transact({samtec::kCmdDriverLevel, 0x04, 0x15}, nullptr, error) ||
        !port->transact({samtec::kCmdDriverInfo, samtec::kSlot}, nullptr, error) ||
        !port->transact(samtec::baudrateCommand(config.nominalBitrateBps), nullptr, error) ||
        !port->transact(samtec::startCommand(), &answer, error)) {
        return false;
    }

    // Wait for the box to report the driver running.
    bool started = false;
    port->take(answer, &started);
    for (int i = 0; i < 50 && !started; ++i) {
        if (!port->poll(&answer, error)) return false;
        port->take(answer, &started);
        if (!started) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!started) {
        if (error) *error = "The HS+ did not confirm that its CAN driver started.";
        return false;
    }
    // The box hands over frames it buffered before the start, with
    // meaningless time deltas. Drop them until a poll comes back empty.
    for (int i = 0; i < 50; ++i) {
        if (!port->poll(&answer, error)) return false;
        if (!port->take(answer)) break;
    }
    port->rx.clear();
    port->clockUs = 0;

    ports_[channelId] = std::move(port);
    return true;
}

void SamtecBackend::uninitialize(uint64_t channelId) {
    auto it = ports_.find(channelId);
    if (it == ports_.end()) return;
    std::string ignored;
    it->second->transact({samtec::kCmdDriverLevel, 0x04, 0x05}, nullptr, &ignored);
    ports_.erase(it);
}

bool SamtecBackend::readFrame(uint64_t channelId, CanFrame* out, std::string* error) {
    Port* port = find(channelId, error);
    if (!port) return false;
    // Callers spin on readFrame. The box batches events, so one USB poll
    // per millisecond loses nothing and keeps the USB link quiet.
    if (port->rx.empty()) {
        const auto now = std::chrono::steady_clock::now();
        if (now - port->lastPoll < std::chrono::milliseconds(1)) return false;
        port->lastPoll = now;
        std::vector<uint8_t> answer;
        if (!port->poll(&answer, error)) return false;
        port->take(answer);
    }
    if (port->rx.empty()) return false;
    *out = port->rx.front();
    port->rx.pop_front();
    return true;
}

bool SamtecBackend::writeFrame(uint64_t channelId, const CanFrame& frame, std::string* error) {
    Port* port = find(channelId, error);
    if (!port) return false;
    const std::vector<uint8_t> cmd = samtec::transmitCommand(port->seq, frame);
    if (cmd.empty()) {
        if (error) *error = "The samtec HS+ only sends classic CAN frames (0 to 8 data bytes).";
        return false;
    }
    ++port->seq;
    std::vector<uint8_t> answer;
    if (!port->transact(cmd, &answer, error)) return false;
    port->take(answer); // a transmit answer can carry events, like a poll's
    return true;
}

} // namespace cantrip
