// samtec HS+ wire protocol: every expected byte string below was captured
// from a real HS+ on USB, either driven by samtec's own test program or
// by SamtecBackend, so these tests pin the encoding to what the box
// actually accepts.
#include <QtTest>

#include "../../common/SamtecProtocol.h"

using namespace cantrip;
using namespace cantrip::samtec;

namespace {

std::vector<uint8_t> bytes(const char* hexText) {
    const QByteArray raw = QByteArray::fromHex(QByteArray(hexText));
    return std::vector<uint8_t>(raw.begin(), raw.end());
}

QByteArray hex(const std::vector<uint8_t>& v) {
    return QByteArray(reinterpret_cast<const char*>(v.data()), int(v.size())).toHex();
}

} // namespace

class TestSamtecProtocol : public QObject {
    Q_OBJECT

private slots:
    void framesShortCommands() {
        // Poll and identify, as samtec's tool sent them.
        QCOMPARE(hex(frameCommand(pollCommand(0x01))), QByteArray("000005470" "10ffb57"));
        QCOMPARE(hex(frameCommand({kCmdIdentify})), QByteArray("0000020103"));
        QCOMPARE(hex(frameCommand({kCmdDriverLevel, 0x04, 0x05})), QByteArray("0000044c040559"));
    }

    void checksumWrapsOnLongCommands() {
        // samtec's tool sending 0x7E0 with its own handle (0x629A).
        const std::vector<uint8_t> body = bytes("48ac0ffb0500629a000007e01122334455667788");
        QCOMPARE(hex(frameCommand(body)), QByteArray("0000154" "8ac0ffb0500629a000007e011223344556677885f"));
    }

    void setupCommandsMatchSamtecsOwn() {
        QCOMPARE(hex(frameCommand(keyParametersCommand())),
                 QByteArray("00001a5f00000002000000010000000400000000000000010000000586"));
        QCOMPARE(hex(frameCommand(baudrateCommand(500000))), QByteArray("0000105c050001000027100000010007a12072"));
        QCOMPARE(hex(startCommand()), QByteArray("41052001"));
    }

    void transmitCommandCarriesIdAndData() {
        CanFrame f;
        f.id = 0x101;
        f.dlc = 1;
        f.data[0] = 0x01;
        QCOMPARE(hex(transmitCommand(0x01, f)), QByteArray("48010ffb05006001000001010" "1"));

        f.id = 0x18DAF110;
        f.extended = true;
        f.dlc = 3;
        f.data[0] = 0x11; f.data[1] = 0x22; f.data[2] = 0x33;
        QCOMPARE(hex(transmitCommand(0x02, f)), QByteArray("48020ffb0500600118daf110112233"));
    }

    void refusesWhatTheBoxCannotSend() {
        CanFrame fd;
        fd.fd = true;
        fd.dlc = 9;
        QVERIFY(transmitCommand(0, fd).empty());
        CanFrame tooLong;
        tooLong.dlc = 9;
        QVERIFY(transmitCommand(0, tooLong).empty());
    }

    void readsTheFirmwareName() {
        QCOMPARE(firmwareName(bytes("020143414e2d49534f393134312d54657374657200")), std::string("CAN-ISO9141-Tester"));
        QCOMPARE(firmwareName(bytes("010000")), std::string());
    }

    void answerSizeFromHeader() {
        QCOMPARE(answerSize(bytes("0000")), size_t(0));
        QCOMPARE(answerSize(bytes("000003010000")), size_t(6));
        QCOMPARE(answerSize(bytes("000159")), size_t(3 + 0x159));
    }

    void parsesAReceivedFrame() {
        // A 0x456 frame from the PEAK, 100 000 us after the previous event,
        // with the one trailing byte the box adds after the last record.
        const auto events = parseEvents(bytes(
            "0247001d05ee00000120040000080000" "0186a000000456010203000000000000"));
        QCOMPARE(events.size(), size_t(1));
        QCOMPARE(events[0].type, kEventData);
        QCOMPARE(events[0].subtype, kSubReceived);
        QCOMPARE(events[0].deltaUs, 100000u);
        QCOMPARE(events[0].frame.id, 0x456u);
        QVERIFY(!events[0].frame.extended);
        QCOMPARE(events[0].frame.dlc, uint8_t(8));
        QCOMPARE(events[0].frame.data[2], uint8_t(0x03));
    }

    void parsesABatchWithTextAndEcho() {
        // A text record (samtec's driver log), the echo of a frame we sent,
        // then a received frame, all in one answer.
        const auto events = parseEvents(bytes(
            "0247"
            "003405ee629a0201000003ec2028" "70726f746f636f6c732f63616e5f6469726563742f63616e5f6469726563743a3133373129" "00"
            "001605026001012104000001000000a7f800000101" "01"
            "001d05ee00000120040000080000" "0186a000000456010203000000000000"));
        QCOMPARE(events.size(), size_t(3));
        QCOMPARE(events[0].type, kEventText);
        QCOMPARE(events[1].type, kEventData);
        QCOMPARE(events[1].subtype, kSubSent);
        QCOMPARE(events[1].handle, kHandleSend);
        QCOMPARE(events[1].frame.id, 0x101u);
        QCOMPARE(events[1].frame.dlc, uint8_t(1));
        QCOMPARE(events[2].subtype, kSubReceived);
        QCOMPARE(events[2].frame.id, 0x456u);
    }

    void parsesTheStartStatus() {
        const auto events = parseEvents(bytes("0247000805002001040100"));
        QCOMPARE(events.size(), size_t(1));
        QCOMPARE(events[0].type, kEventStatus);
        QCOMPARE(events[0].handle, kHandleStart);
    }

    void ignoresAnswersWithoutEvents() {
        QVERIFY(parseEvents(bytes("010000")).empty());
        QVERIFY(parseEvents(bytes("0247")).empty());
        // A record claiming more bytes than the answer holds is dropped,
        // not read past the end.
        QVERIFY(parseEvents(bytes("0247001d05ee000001200400")).empty());
    }
};

QTEST_GUILESS_MAIN(TestSamtecProtocol)
#include "tst_samtec_protocol.moc"
