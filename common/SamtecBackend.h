// AVlabs CAN backend for the samtec HS+ Interface (USB VID 0x0F6F, PID
// 0x091A).
//
// samtec publishes no wire protocol, and its own API (the samDiaX ActiveX
// control) is 32-bit and licence-locked. So this backend talks to the box
// directly over WinUSB, with the protocol in SamtecProtocol.h, which was
// read off a USB capture of samtec's own test program.
//
// Scope, on purpose:
//   - one CAN channel per box (the CAN multiplexer is left on its default
//     line, which is connector CAN1 on the boxes this was built against);
//   - classic CAN only, the HS+ has no CAN FD;
//   - the box must already run samtec's "CAN-ISO9141-Tester" firmware.
//     This backend never flashes anything. If the firmware is missing, open
//     the box once in samtec's own tools, which install it.
//
// Like PCAN-Basic, the box serves one program at a time, so Send Message
// reaches it through the capture's transmit pipe (needsTxPipe()).
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "AVlabsCanBackend.h"

namespace cantrip {

class SamtecBackend : public IAvlabsCanBackend {
public:
    // Never fails: WinUSB ships with Windows. A machine with no HS+ plugged
    // in still gets the backend, it just lists no channels.
    static std::unique_ptr<SamtecBackend> load(std::string* error);
    ~SamtecBackend() override;

    std::string id() const override { return "samtec"; }
    std::string displayName() const override { return "samtec"; }
    bool needsTxPipe() const override { return true; }

    // One channel per plugged-in box. channelId is the box's serial number.
    std::vector<CanChannelInfo> enumerateChannels() const override;

    bool initialize(uint64_t channelId, const CanBitrateConfig& config,
                     bool requestOwnership, std::string* error) override;
    void uninitialize(uint64_t channelId) override;

    bool readFrame(uint64_t channelId, CanFrame* out, std::string* error) override;
    bool writeFrame(uint64_t channelId, const CanFrame& frame, std::string* error) override;

private:
    struct Port;
    SamtecBackend();
    Port* find(uint64_t channelId, std::string* error);

    std::map<uint64_t, std::unique_ptr<Port>> ports_;
};

} // namespace cantrip
