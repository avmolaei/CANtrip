#include "SamtecProtocol.h"

#include <algorithm>
#include <cstring>

namespace cantrip::samtec {

namespace {

void putBe32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(uint8_t(x >> 24));
    v.push_back(uint8_t(x >> 16));
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x));
}

uint32_t getBe32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

} // namespace

std::vector<uint8_t> frameCommand(const std::vector<uint8_t>& body) {
    const size_t len = body.size() + 1;
    std::vector<uint8_t> msg;
    msg.reserve(body.size() + 4);
    msg.push_back(0x00);
    msg.push_back(uint8_t(len >> 8));
    msg.push_back(uint8_t(len));
    msg.insert(msg.end(), body.begin(), body.end());
    uint8_t sum = uint8_t(msg[1] + msg[2]);
    for (uint8_t b : body) sum = uint8_t(sum + b);
    msg.push_back(sum);
    return msg;
}

size_t answerSize(const std::vector<uint8_t>& buf) {
    if (buf.size() < 3) return 0;
    return 3 + ((size_t(buf[1]) << 8) | buf[2]);
}

std::string firmwareName(const std::vector<uint8_t>& answer) {
    if (answer.size() < 3 || answer[0] != 0x02 || answer[1] != kCmdIdentify) return {};
    const char* text = reinterpret_cast<const char*>(&answer[2]);
    return std::string(text, strnlen(text, answer.size() - 2));
}

std::vector<uint8_t> keyParametersCommand() {
    // Bus 2 = CAN, channel 1, function 4 = bus direct, protocol 0 = none,
    // instance 1, then the slot the driver should live in.
    std::vector<uint8_t> cmd{kCmdSetKeyParameters};
    for (uint32_t v : {2u, 1u, 4u, 0u, 1u, uint32_t(kSlot)}) putBe32(cmd, v);
    return cmd;
}

std::vector<uint8_t> baudrateCommand(uint32_t bitrateBps) {
    std::vector<uint8_t> cmd{kCmdSetParameters, kSlot, 0x00, 0x01};
    putBe32(cmd, kPidBaudrate);
    cmd.insert(cmd.end(), {0x00, 0x00, 0x01});
    putBe32(cmd, bitrateBps);
    return cmd;
}

std::vector<uint8_t> startCommand() {
    return {kCmdStart, kSlot, uint8_t(kHandleStart >> 8), uint8_t(kHandleStart & 0xFF)};
}

std::vector<uint8_t> pollCommand(uint8_t seq) {
    return {kCmdPoll, seq, 0x0F, 0xFB};
}

std::vector<uint8_t> transmitCommand(uint8_t seq, const CanFrame& frame) {
    if (frame.fd || frame.dlc > 8) return {};
    std::vector<uint8_t> cmd{kCmdTransmit, seq, 0x0F, 0xFB, kSlot, 0x00,
                             uint8_t(kHandleSend >> 8), uint8_t(kHandleSend & 0xFF)};
    // The box picks 11 or 29 bits from the ID's value (its frame format
    // parameter is left on "automatic"), so an extended ID of 0x7FF or
    // below goes out as a standard frame.
    putBe32(cmd, frame.id & 0x1FFFFFFFu);
    cmd.insert(cmd.end(), frame.data, frame.data + frame.dlc);
    return cmd;
}

std::vector<Event> parseEvents(const std::vector<uint8_t>& answer) {
    std::vector<Event> events;
    if (answer.size() < 2 || answer[0] != 0x02 || answer[1] != kCmdPoll) return events;
    size_t i = 2;
    while (i + 2 <= answer.size()) {
        const size_t recLen = (size_t(answer[i]) << 8) | answer[i + 1];
        if (recLen < 2 || i + recLen > answer.size()) break;
        const uint8_t* r = &answer[i + 2];
        const size_t n = recLen - 2;
        i += recLen;
        // Record: [0] slot, [1] poll sequence number, [2..3] handle,
        // [4] type, [5] subtype, then the type's own fields.
        if (n < 6 || r[0] != kSlot) continue;
        Event ev;
        ev.handle = uint16_t((r[2] << 8) | r[3]);
        ev.type = r[4];
        ev.subtype = r[5];
        if (ev.type == kEventData) {
            // [6] ID length (4), [7..8] flags, [9] data length,
            // [10] unknown (0), [11..14] microseconds since the previous
            // event, [15..18] CAN ID, then the data.
            if (n < 19) continue;
            const uint8_t dataLen = std::min<uint8_t>(r[9], 8);
            if (n < size_t(19) + dataLen) continue;
            const uint16_t flags = uint16_t((r[7] << 8) | r[8]);
            ev.deltaUs = getBe32(&r[11]);
            ev.frame.id = getBe32(&r[15]) & 0x1FFFFFFFu;
            // samtec's API documents bit 0 of these flags as "29-bit ID"
            // and bit 1 as "error frame". Neither has been seen set on the
            // wire yet, so an ID over 0x7FF also counts as extended.
            ev.frame.extended = (flags & 0x0001) != 0 || ev.frame.id > 0x7FF;
            ev.frame.error = (flags & 0x0002) != 0;
            ev.frame.dlc = dataLen;
            std::memcpy(ev.frame.data, &r[19], dataLen);
        }
        events.push_back(ev);
    }
    return events;
}

} // namespace cantrip::samtec
