// Checks the packet the firmware sends: CRC-16 (MODBUS), field layout, and refusal of an oversize sweep.
#include <Arduino.h>
#include "serial_protocol.h"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static uint16_t u16(const std::string& b, size_t i) { return (uint16_t)((uint8_t)b[i] | ((uint8_t)b[i + 1] << 8)); }
static uint32_t u32(const std::string& b, size_t i) { return u16(b, i) | ((uint32_t)u16(b, i + 2) << 16); }

int main() {
    // the standard CRC-16/MODBUS check value
    CHECK(SerialProtocol::crc16((const uint8_t*)"123456789", 9) == 0x4B37);
    CHECK(SerialProtocol::crc16((const uint8_t*)"", 0) == 0xFFFF);

    Serial.capture = true;
    static uint16_t s[1000];
    for (int i = 0; i < 1000; i++) s[i] = (uint16_t)((i * 37 + (i > 500 ? 1800 : 0)) & 0x0FFF);

    CHECK(SerialProtocol::sendPacket(s, 1000, 0x01020304));
    const std::string& p = Serial.bin;
    CHECK(p.size() == 8 + 1000 * 2 + 2 && p.size() == 2010);
    CHECK((uint8_t)p[0] == 0x55 && (uint8_t)p[1] == 0xAA);          // 0xAA55, little endian: 55 AA on the wire
    CHECK(u16(p, 2) == 1000);
    CHECK(u32(p, 4) == 0x01020304);
    bool same = true; for (int i = 0; i < 1000; i++) if (u16(p, 8 + i * 2) != s[i]) same = false;
    CHECK(same);
    CHECK(u16(p, 2008) == SerialProtocol::crc16((const uint8_t*)p.data() + 8, 2000));   // CRC covers the samples only

    // a flipped bit changes the CRC (what the app uses to reject a damaged packet)
    std::string q = p; q[100] ^= 0x01;
    CHECK(SerialProtocol::crc16((const uint8_t*)q.data() + 8, 2000) != u16(p, 2008));

    // the whole packet goes out in ONE write, so nothing can be printed in the middle of it
    Serial.bin.clear();
    CHECK(SerialProtocol::sendPacket(s, 10, 5));
    CHECK(Serial.bin.size() == 8 + 10 * 2 + 2 && u16(Serial.bin, 2) == 10);

    // more samples than the buffer holds is refused and nothing is sent
    Serial.bin.clear();
    CHECK(!SerialProtocol::sendPacket(s, 1001, 9));
    CHECK(Serial.bin.empty());

    // the sweep counter wraps without trouble
    Serial.bin.clear();
    CHECK(SerialProtocol::sendPacket(s, 1000, 0xFFFFFFFFu) && u32(Serial.bin, 4) == 0xFFFFFFFFu);

    if (bad) return 1;
    puts("packet protocol OK");
    return 0;
}
