// The samtec HS+ Interface's USB wire protocol, as far as CANtrip needs it.
// Pure byte handling with no USB or Windows code, so it can be unit tested
// against bytes captured from the real box. SamtecBackend does the USB side.
//
// samtec doesn't publish this protocol. Everything here was read off a USB
// capture of samtec's own test program driving a real HS+ (firmware
// "CAN-ISO9141-Tester" 5.14.4.0); see docs/architecture/samtec-hsplus.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "AVlabsCanBackend.h"

namespace cantrip::samtec {

// The protocol driver slot samtec's software used for CAN direct. Every
// per-driver command and every event record carries it.
constexpr uint8_t kSlot = 0x05;

// Command bytes. The names are ours, samtec's aren't known.
constexpr uint8_t kCmdIdentify = 0x01;        // answer: 02 01 "<firmware name>" 00
constexpr uint8_t kCmdStart = 0x41;           // 41 <slot> <handle>
constexpr uint8_t kCmdPoll = 0x47;            // 47 <seq> 0F FB: up to 0x0FFB bytes of events, please
constexpr uint8_t kCmdTransmit = 0x48;        // 48 <seq> 0F FB <slot> 00 <handle> <id> <data>
constexpr uint8_t kCmdDriverLevel = 0x4C;     // 4C 04 <level>
constexpr uint8_t kCmdDriverInfo = 0x54;      // 54 <slot>
constexpr uint8_t kCmdSetParameters = 0x5C;   // 5C <slot> <count> {<pid> 00 00 01 <value>}
constexpr uint8_t kCmdSetKeyParameters = 0x5F;

// Event record types (record byte 4).
constexpr uint8_t kEventData = 0x01;
constexpr uint8_t kEventText = 0x02;
constexpr uint8_t kEventStatus = 0x04;
// Data record subtypes (record byte 5).
constexpr uint8_t kSubReceived = 0x20;
constexpr uint8_t kSubSent = 0x21;            // the box's echo of a frame we sent

// Handles are a 16-bit cookie the box echoes back in events. samtec's tool
// puts the operation in the top nibble (2 = start, 6 = send) and the
// user's block ID below it; CANtrip always uses block ID 1.
constexpr uint16_t kHandleStart = 0x2001;
constexpr uint16_t kHandleSend = 0x6001;

constexpr uint32_t kPidBaudrate = 10000;      // PID_BAUDRATE in samtec's samParaDefs.h

// The only firmware this backend drives. samtec's tools install it.
constexpr const char* kFirmwareName = "CAN-ISO9141-Tester";

// Wraps a command body for the OUT pipe: 00 <len hi> <len lo> <body> <sum>.
// len counts the body plus the checksum byte; the checksum is the low byte
// of the sum of both length bytes and the body.
std::vector<uint8_t> frameCommand(const std::vector<uint8_t>& body);

// Answers on the IN pipe are 00 <len hi> <len lo> then len bytes. Returns
// how many bytes the whole answer takes once its 3-byte header is in
// `buf`, or 0 when fewer than 3 bytes have arrived.
size_t answerSize(const std::vector<uint8_t>& buf);

// The firmware name from an identify answer (body without the 3-byte
// header), or "" when it isn't one.
std::string firmwareName(const std::vector<uint8_t>& answer);

// The setup commands, in the order samtec's software sends them.
std::vector<uint8_t> keyParametersCommand();  // CAN, channel 1, bus direct, no protocol
std::vector<uint8_t> baudrateCommand(uint32_t bitrateBps);
std::vector<uint8_t> startCommand();
std::vector<uint8_t> pollCommand(uint8_t seq);
// Returns an empty vector when the frame can't be sent (FD, or over 8 bytes).
std::vector<uint8_t> transmitCommand(uint8_t seq, const CanFrame& frame);

// One record out of a poll or transmit answer.
struct Event {
    uint8_t type = 0;
    uint8_t subtype = 0;
    uint16_t handle = 0;
    uint32_t deltaUs = 0;   // data records only: microseconds since the previous event
    CanFrame frame;         // data records only; timestampUs left at 0
};

// Splits a poll or transmit answer (body without the 3-byte header) into
// its records. Such an answer is 02 47 then records, each <len hi> <len lo>
// (counting those two bytes) and the record itself. Anything else, such as
// 01 00 00 for "nothing to report", yields no events.
std::vector<Event> parseEvents(const std::vector<uint8_t>& answer);

} // namespace cantrip::samtec
