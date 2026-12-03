// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace RadProUpdate
{
// STM32 USART ROM protocol (AN3155), also used by the upstream installer.

/**
 * Byte transport to the STM32 system bootloader. Implemented over the USB
 * CDC firmware session in RadProUpdateService and by a fake in
 * `radpro_update_protocol_test`.
 */
class Transport
{
public:
    /** Virtual destructor for polymorphic deletion. */
    virtual ~Transport() = default;

    /**
     * Sends bytes to the bootloader.
     *
     * @param data Bytes to send; not retained after the call.
     * @param size Number of bytes.
     * @return True when all bytes were queued for transmission.
     */
    virtual bool write(const uint8_t *data, size_t size) = 0;

    /**
     * Receives exactly @p size bytes.
     *
     * @param data      Destination buffer of at least @p size bytes.
     * @param size      Number of bytes to read.
     * @param timeoutMs Maximum wait for all bytes (ms).
     * @return True when all bytes arrived in time.
     */
    virtual bool read(uint8_t *data, size_t size, uint32_t timeoutMs) = 0;

    /** Discards any bytes already received. */
    virtual void drain() = 0;
};

/**
 * Minimal AN3155 client used to flash Rad Pro detectors. Every command is sent
 * as the command byte followed by its complement and must be answered with
 * ACK (0x79); NACK (0x1F) or a timeout fails the command. Multi-byte
 * parameters are followed by an XOR checksum. Never issues readout-unprotect,
 * write-unprotect or mass-erase commands.
 *
 * All methods block on the transport; the longest single wait is 4000 ms for
 * a page erase ACK.
 */
class Stm32Bootloader
{
public:
    /**
     * @param transport Byte transport; must outlive this object.
     */
    explicit Stm32Bootloader(Transport &transport) : io_(transport) {}

    /**
     * Synchronizes the bootloader baud rate by sending 0x7F (AN3155 section 2),
     * up to 3 attempts with a 500 ms reply timeout each.
     *
     * @return True on ACK, or on NACK, which the ROM sends when it is already
     *         synchronized.
     */
    bool sync()
    {
        // A second sync byte can return NACK when the ROM is already synced.
        for (int i = 0; i < 3; ++i)
        {
            io_.drain();
            const uint8_t syncByte = 0x7f;
            uint8_t reply = 0;
            if (io_.write(&syncByte, 1) && io_.read(&reply, 1, 500) &&
                (reply == 0x79 || reply == 0x1f))
            {
                return true;
            }
        }
        return false;
    }

    /**
     * Runs Get ID (0x02). The reply must be N = 1 followed by the two-byte
     * product ID and ACK.
     *
     * @param expected Expected STM32 product ID (e.g. 0x460).
     * @return True only when the chip reports exactly @p expected.
     */
    bool identify(uint16_t expected)
    {
        uint8_t reply[4]{};
        return command(0x02) && io_.read(reply, 1, 1000) && reply[0] == 1 &&
               io_.read(reply + 1, 3, 1000) && reply[3] == 0x79 &&
               ((reply[1] << 8) | reply[2]) == expected;
    }

    /**
     * Erases one flash page with Extended Erase (0x44: two-byte count N-1 = 0,
     * two-byte page number) or the legacy Erase (0x43: one-byte count, one-byte
     * page number), waiting up to 4000 ms for the ACK.
     *
     * @param page     Zero-based page index; at most 255 for the legacy command.
     * @param extended True for Extended Erase, false for the legacy command.
     * @return False if @p page is out of range for the legacy command or the
     *         bootloader did not acknowledge.
     */
    bool erasePage(uint16_t page, bool extended)
    {
        if (!extended && page > 255)
        {
            return false;
        }
        uint8_t packet[5] = {0, 0, static_cast<uint8_t>(page >> 8), static_cast<uint8_t>(page), 0};
        if (!extended)
        {
            packet[1] = static_cast<uint8_t>(page);
        }
        return command(extended ? 0x44 : 0x43) && checksumPacket(packet, extended ? 4 : 2, 4000);
    }

    /**
     * Writes one block with Write Memory (0x31): address, then N-1, the data
     * and an XOR checksum over both, waiting up to 2000 ms for the final ACK.
     *
     * @param address Absolute flash address; must be 4-byte aligned.
     * @param data    Bytes to write; at least @p size bytes.
     * @param size    1..256 bytes, a multiple of 4.
     * @return False for invalid arguments or a missing ACK.
     */
    bool writeBlock(uint32_t address, const uint8_t *data, size_t size)
    {
        if (!size || size > 256 || size % 4 || address % 4)
        {
            return false;
        }
        uint8_t packet[258];
        packet[0] = static_cast<uint8_t>(size - 1);
        std::memcpy(packet + 1, data, size);
        return command(0x31) && sendAddress(address) && checksumPacket(packet, size + 1, 2000);
    }

    /**
     * Reads one block with Read Memory (0x11): address, then N-1 with its
     * complement, then waits up to 2000 ms for the data. Fails when the chip is
     * read-protected (NACK).
     *
     * @param address Absolute flash address.
     * @param data    Destination buffer of at least @p size bytes.
     * @param size    1..256 bytes.
     * @return False for invalid arguments, a NACK or a timeout.
     */
    bool readBlock(uint32_t address, uint8_t *data, size_t size)
    {
        if (!size || size > 256)
        {
            return false;
        }
        return command(0x11) && sendAddress(address) && command(static_cast<uint8_t>(size - 1)) &&
               io_.read(data, size, 2000);
    }

    /**
     * Starts the application with Go (0x21).
     *
     * @param address Application base address (vector table).
     * @return True when the bootloader acknowledged the address.
     */
    bool go(uint32_t address) { return command(0x21) && sendAddress(address); }

private:
    /**
     * @param timeout Maximum wait for the reply byte (ms). Defaults to 1000.
     * @return True when the next byte is ACK (0x79).
     */
    bool ack(uint32_t timeout = 1000)
    {
        uint8_t value = 0;
        return io_.read(&value, 1, timeout) && value == 0x79;
    }

    /**
     * Sends a command byte followed by its complement and waits for ACK.
     *
     * @param value Command byte (or N-1 for Read Memory, which uses the same framing).
     * @return True on ACK within 1000 ms.
     */
    bool command(uint8_t value)
    {
        const uint8_t packet[] = {value, static_cast<uint8_t>(value ^ 0xff)};
        return io_.write(packet, sizeof(packet)) && ack();
    }

    /**
     * Appends the XOR checksum of @p size bytes, sends the packet and waits for ACK.
     *
     * @param packet  Buffer with room for @p size + 1 bytes; the checksum is
     *                written to `packet[size]`.
     * @param size    Number of payload bytes.
     * @param timeout Maximum wait for the ACK (ms).
     * @return True on ACK.
     */
    bool checksumPacket(uint8_t *packet, size_t size, uint32_t timeout)
    {
        uint8_t checksum = 0;
        for (size_t i = 0; i < size; ++i)
        {
            checksum ^= packet[i];
        }
        packet[size] = checksum;
        return io_.write(packet, size + 1) && ack(timeout);
    }

    /**
     * Sends a big-endian 32-bit address with its XOR checksum.
     *
     * @param address Absolute address.
     * @return True on ACK within 1000 ms.
     */
    bool sendAddress(uint32_t address)
    {
        uint8_t packet[5] = {static_cast<uint8_t>(address >> 24), static_cast<uint8_t>(address >> 16),
                             static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), 0};
        return checksumPacket(packet, 4, 1000);
    }
    Transport &io_;
};
}
