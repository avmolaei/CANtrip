# samtec HS+ Interface

CANtrip drives the samtec HS+ Interface through `SamtecBackend`
(`common/SamtecBackend.cpp`), with the wire protocol kept apart in
`common/SamtecProtocol.cpp` so it can be unit tested without the box
(`test/unit/tst_samtec_protocol.cpp`).

samtec publishes no wire protocol, and its own programming interface (the
samDiaX ActiveX control) is 32-bit and needs a samtec developer licence.
So the backend talks to the box directly over WinUSB. Everything on this
page was read off a USB capture of samtec's own test program driving a
real HS+, then checked by having CANtrip drive the box against a PEAK
PCAN-USB FD on the same bus.

## What you get

| | |
|---|---|
| Channels | One per box, named `HS+ Interface <serial> CAN 1` |
| Frames | Classic CAN, 11-bit and 29-bit IDs, 0 to 8 data bytes |
| CAN FD | No, the HS+ has none. Asking for FD fails with a clear message |
| Receive and transmit | Yes, including Send Message during a capture |
| Timestamps | From the box, 1 ms resolution (a limit of samtec's firmware) |
| Listen-only | No. Opening the channel always configures it |

## What it needs

- **samtec's WinUSB driver** for the box. It comes with samtec's software
  (samDiaX). CANtrip finds the box through the device interface that
  driver registers.
- **samtec's "CAN-ISO9141-Tester" firmware on the box.** The HS+ keeps
  its firmware in flash. CANtrip never flashes anything and never ships
  samtec firmware: if the box runs something else, CANtrip says so, and
  opening the box once in samtec's own test program (CAN, Bus direct)
  installs it.
- **No other program holding the box.** The HS+ serves one USB handle at
  a time. Close samtec's tools before capturing in CANtrip.

## Known limits

- **One CAN line.** The HS+ seen so far has one CAN controller behind a
  multiplexer. CANtrip leaves the multiplexer on its default line, which
  is connector CAN1 on the boxes this was built against. Choosing another
  line (samtec parameter `PID_CAN_MUX_CHANNEL`, 10997) isn't done yet.
- **Extended IDs of 0x7FF and below** go out as standard frames: the box
  picks 11 or 29 bits from the ID's value. Receiving is unaffected.
- **Frames nobody acknowledges stay in the box.** With no other node on
  the bus, the box keeps retrying a transmitted frame. They have been
  seen going out later, once a second node showed up.
- **Bus errors** aren't reported yet. samtec's API documents an "error
  frame" flag on received frames, and the backend maps it, but it has
  never been seen set.

## The protocol

All traffic is bulk transfers on endpoints `0x02` (out) and `0x82` (in).
Every command gets exactly one answer.

### Framing

Out: `00 <len hi> <len lo> <body> <sum>`. `len` counts the body plus the
checksum byte. The checksum is the low byte of the sum of both length
bytes and the body.

In: `00 <len hi> <len lo>` then `len` bytes. The first of those bytes is
`01` for a short status (`01 00 00` is "OK, nothing to report") or `02`
followed by the command byte it answers.

### Session

| Step | Command body | Answer |
|---|---|---|
| Identify | `01` | `02 01 "CAN-ISO9141-Tester" 00` |
| Driver level | `4C 04 05` | `01 00 00` |
| Key parameters | `5F` then six big-endian 32-bit values: bus `2` (CAN), channel `1`, function `4` (bus direct), protocol `0`, instance `1`, slot `5` | `01 00 00` |
| Driver level | `4C 04 15` | `01 00 00` |
| Driver info | `54 05` | `02 54 ...` |
| Bit rate | `5C 05 00 01 00 00 27 10 00 00 01 <bitrate, 32-bit>` (parameter 10000 is `PID_BAUDRATE`) | `01 00 00` |
| Start | `41 05 20 01` | `01 00 00`, then a status event |
| Poll | `47 <seq> 0F FB` | events, or `01 00 00` |
| Transmit | `48 <seq> 0F FB 05 00 60 01 <id, 32-bit> <data>` | `01 00 00`; the echo arrives on a later poll |
| Close | `4C 04 05` | `01 00 00` |

`05` is the protocol driver slot samtec's software uses for CAN direct.
`0F FB` asks for up to 0x0FFB bytes of events. `20 01` and `60 01` are
handles the box echoes back in events: samtec's test program puts the
operation in the top nibble (2 = start, 6 = send) and the user's block ID
below it.

### Events

A poll answer is `02 47` followed by records, each
`<len hi> <len lo>` (counting those two bytes) then:

| Byte | Meaning |
|---|---|
| 0 | Slot (`05`) |
| 1 | Sequence number of the poll that collected it |
| 2-3 | Handle (`00 00` for received frames) |
| 4 | Type: `01` data, `02` text from samtec's driver, `04` status |
| 5 | Data subtype: `20` received, `21` echo of a frame we sent |

A data record continues with `04` (ID length), two flag bytes, the data
length, one unknown byte, the time since the previous event in
microseconds (32-bit), the CAN ID (32-bit) and the data. A busy bus
gives several records in one answer.

### Firmware

For the record, not used by CANtrip: samtec's tools update the firmware by
restarting the box into its boot loader (`15`, answer "F-BIOS"), loading
a flasher into RAM (commands `0F`/`10`, answer "FLASHER VERSION 3") and
writing the image in 1006-byte blocks (command `21`). The images are the
base64 blocks inside samtec's `.sfh` files.
