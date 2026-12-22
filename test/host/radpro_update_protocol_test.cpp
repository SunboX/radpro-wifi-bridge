// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "RadProUpdate/SerialTrace.h"
#include "RadProUpdate/Stm32Bootloader.h"
#include "RadProUpdate/FirmwareCatalog.h"
#include <cassert>
#include <deque>
#include <iostream>
#include <string>
#include <vector>

/** Fake serial transport that records every write and replays scripted bootloader reply bytes. */
struct Fake : RadProUpdate::Transport
{
    std::vector<std::vector<uint8_t>> sent;
    std::deque<uint8_t> replies;
    bool writeOk = true;

    /**
     * Records one write as a separate frame.
     * @param data Bytes to send; must not be null when @p size is non-zero.
     * @param size Number of bytes.
     * @return `writeOk`.
     */
    bool write(const uint8_t *data, size_t size) override
    {
        sent.emplace_back(data, data + size);
        return writeOk;
    }

    /**
     * Pops scripted reply bytes. The timeout is ignored.
     * @param data Destination buffer of at least @p size bytes.
     * @param size Number of bytes to read.
     * @return True when enough scripted bytes were queued; false without consuming any otherwise.
     */
    bool read(uint8_t *data, size_t size, uint32_t) override
    {
        if (replies.size() < size)
        {
            return false;
        }
        for (size_t i = 0; i < size; ++i)
        {
            data[i] = replies.front();
            replies.pop_front();
        }
        return true;
    }

    /** Does nothing; there is no pending input to discard. */
    void drain() override {}

    /**
     * Accepts every frame format; the scripted replies do not depend on it.
     * @return Always true.
     */
    bool setEvenParity(bool) override { return true; }
};

/**
 * STM32 ROM bootloader behind a serial line that is modelled bit by bit, so that a receiver with the
 * wrong frame format misreads replies the way a real adapter does. Baud rate and host-to-ROM bytes
 * are always received correctly.
 */
struct UartRom : RadProUpdate::Transport
{
    bool romParity = true;      ///< Frame format of the ROM: true for 8E1, false for 8N1.
    bool adapterParity = true;  ///< Frame format of the USB adapter.
    bool answers = true;        ///< False for a detector that never replies.
    bool acceptsFormat = true;  ///< Result of setEvenParity().
    uint16_t productId = 0x435; ///< Chip ID that Get ID reports.
    int formatChanges = 0;      ///< Number of setEvenParity() calls.
    std::vector<uint8_t> commands; ///< Command bytes the ROM accepted.
    std::deque<uint8_t> received;  ///< Bytes as the adapter decoded them.
    bool synced = false;
    int pending = -1; ///< First byte of an incomplete command, or -1.

    /**
     * Puts a back-to-back reply on the line in the ROM's format and decodes it in the adapter's.
     * @param bytes Reply bytes.
     */
    void reply(const std::vector<uint8_t> &bytes)
    {
        std::vector<int> line{1}; // Idle level.
        for (const uint8_t byte : bytes)
        {
            int ones = 0;
            line.push_back(0);
            for (int bit = 0; bit < 8; ++bit)
            {
                line.push_back((byte >> bit) & 1);
                ones += (byte >> bit) & 1;
            }
            if (romParity)
            {
                line.push_back(ones % 2);
            }
            line.push_back(1);
        }
        line.insert(line.end(), 24, 1);
        const size_t frame = adapterParity ? 11 : 10;
        for (size_t i = 1; i + frame <= line.size(); ++i)
        {
            if (line[i] != 0 || line[i - 1] != 1)
            {
                continue; // A frame starts with a falling edge.
            }
            uint8_t value = 0;
            for (int bit = 0; bit < 8; ++bit)
            {
                value |= static_cast<uint8_t>(line[i + 1 + bit] << bit);
            }
            received.push_back(value);
            i += frame - 1; // Continue after the stop bit, whatever its level was.
        }
    }

    /**
     * Feeds bytes to the ROM: 0x7F synchronizes once, later bytes form command/complement pairs.
     * @param data Bytes; must not be null when @p size is non-zero.
     * @param size Number of bytes.
     * @return Always true.
     */
    bool write(const uint8_t *data, size_t size) override
    {
        for (size_t i = 0; answers && i < size; ++i)
        {
            if (!synced)
            {
                synced = data[i] == 0x7f;
                reply({static_cast<uint8_t>(synced ? 0x79 : 0x1f)});
            }
            else if (pending < 0)
            {
                pending = data[i];
            }
            else
            {
                const bool valid = (pending ^ data[i]) == 0xff;
                if (valid)
                {
                    commands.push_back(static_cast<uint8_t>(pending));
                }
                if (valid && pending == 0x02)
                {
                    reply({0x79, 1, static_cast<uint8_t>(productId >> 8), static_cast<uint8_t>(productId), 0x79});
                }
                else
                {
                    reply({0x1f});
                }
                pending = -1;
            }
        }
        return true;
    }

    /**
     * Pops decoded bytes. The timeout is ignored.
     * @param data Destination buffer of at least @p size bytes.
     * @param size Number of bytes to read.
     * @return False without consuming any when fewer than @p size bytes are available.
     */
    bool read(uint8_t *data, size_t size, uint32_t) override
    {
        if (received.size() < size)
        {
            return false;
        }
        for (size_t i = 0; i < size; ++i)
        {
            data[i] = received.front();
            received.pop_front();
        }
        return true;
    }

    /** Discards all decoded bytes. */
    void drain() override { received.clear(); }

    /**
     * Changes the adapter's frame format when acceptsFormat is set.
     * @param even True for 8E1, false for 8N1.
     * @return acceptsFormat.
     */
    bool setEvenParity(bool even) override
    {
        ++formatChanges;
        if (acceptsFormat)
        {
            adapterParity = even;
        }
        return acceptsFormat;
    }
};

/**
 * Verifies the bootloader handshake: a ROM in 8E1 is identified without a format change, a ROM that kept
 * the application's 8N1 is identified after one switch, and a silent ROM, another chip, or an adapter
 * that refuses the switch never counts as ready. Only Get ID is ever sent.
 */
void testHandshakeFrameFormat()
{
    using namespace RadProUpdate;
    {
        UartRom io;
        assert(Stm32Bootloader(io).connect(0x435) == Handshake::Ready);
        assert(io.formatChanges == 0 && io.adapterParity);
        assert(io.commands == std::vector<uint8_t>({0x02}));
    }
    {
        // Bytes captured from an FS-5000 on Rad Pro 3.1.1: ACK, ACK, then 0x40 in place of N = 1.
        UartRom io;
        io.romParity = false;
        const uint8_t sync = 0x7f;
        const uint8_t getId[] = {0x02, 0xfd};
        io.write(&sync, 1);
        io.write(getId, 2);
        assert(io.received.size() >= 3 && io.received[0] == 0x79 && io.received[1] == 0x79 && io.received[2] == 0x40);
    }
    {
        UartRom io;
        io.romParity = false;
        assert(Stm32Bootloader(io).connect(0x435) == Handshake::Ready);
        assert(io.formatChanges == 1 && !io.adapterParity && io.received.empty());
        assert(io.commands == std::vector<uint8_t>({0x02, 0x02}));
    }
    for (const bool parity : {true, false})
    {
        UartRom io;
        io.romParity = parity;
        io.productId = 0x460;
        assert(Stm32Bootloader(io).connect(0x435) == Handshake::NotIdentified);
        assert(io.formatChanges == (parity ? 0 : 1)); // A readable reply from another chip is final.
    }
    {
        UartRom io;
        io.answers = false;
        assert(Stm32Bootloader(io).connect(0x435) == Handshake::NoSync);
        assert(io.formatChanges == 0 && io.commands.empty());
    }
    {
        UartRom io;
        io.romParity = false;
        io.acceptsFormat = false;
        assert(Stm32Bootloader(io).connect(0x435) == Handshake::NotIdentified);
        assert(io.commands == std::vector<uint8_t>({0x02}));
    }
}

/**
 * Verifies release parsing and ordering: two- and three-component releases parse, a missing patch
 * level counts as 0, and signs, spaces, suffixes, empty or oversized components are rejected.
 */
void testVersions()
{
    using namespace RadProUpdate;
    Version version{9, 9, 9};
    assert(parseVersion("3.2", version) && version.major == 3 && version.minor == 2 && version.patch == 0);
    assert(parseVersion("3.1.1", version) && version.major == 3 && version.minor == 1 && version.patch == 1);
    for (const char *invalid : {"", "3", "3.", "3.2.", ".2", "3..2", "3.2.1.1", "3.-1.1", "+3.2", " 3.2", "3.2 ",
                                "3.1beta1", "3.1test17", "1000.0", "3.0001", "v3.2"})
    {
        version = {7, 7, 7};
        assert(!parseVersion(invalid, version));
        assert(version.major == 7 && version.minor == 7 && version.patch == 7); // Unchanged on failure.
    }
    assert(parseFirmwareVersion("Rad Pro 3.2", version) && version.minor == 2);
    assert(!parseFirmwareVersion("Rad Pro  3.2", version));
    assert(!parseFirmwareVersion("rad pro 3.2", version));
    assert(!parseFirmwareVersion("GMC-800Re 1.10", version));
    assert(compareVersions({3, 2, 0}, {3, 1, 1}) > 0);
    assert(compareVersions({3, 1, 1}, {3, 2, 0}) < 0);
    assert(compareVersions({3, 2, 0}, {3, 2, 0}) == 0);
    assert(compareVersions({4, 0, 0}, {3, 9, 9}) > 0);
}

/**
 * Verifies which running firmware may be updated to a target release: stable 3.x from 3.0.2 up to the
 * target itself (reinstall, language change), never test builds, other majors, or downgrades.
 */
void testSupportedFirmware()
{
    using namespace RadProUpdate;
    assert(!supportsFirmware("Rad Pro 3.0", "3.2"));
    assert(!supportsFirmware("Rad Pro 3.0.1", "3.2"));
    assert(!supportsFirmware("Rad Pro 3.1test17", "3.2"));
    assert(!supportsFirmware("Rad Pro 4.0.0", "3.2"));
    assert(!supportsFirmware("Rad Pro 3.1.1 garbage", "3.2"));
    assert(!supportsFirmware("Rad Pro 3.2.1", "3.2")); // Newer than the catalog: no downgrade.
    assert(!supportsFirmware("Rad Pro 3.3", "3.2"));
    assert(!supportsFirmware("Rad Pro 3.1.1", "4.0")); // A catalog for another major is never used.
    assert(!supportsFirmware("Rad Pro 3.1.1", "3.2beta1"));
    assert(supportsFirmware("Rad Pro 3.0.2", "3.2"));
    assert(supportsFirmware("Rad Pro 3.1", "3.2"));
    assert(supportsFirmware("Rad Pro 3.1.1", "3.2"));
    assert(supportsFirmware("Rad Pro 3.2", "3.2"));
    assert(supportsFirmware("Rad Pro 3.1.1", kVersion));
    Version catalog{};
    assert(parseVersion(kVersion, catalog) && catalog.major == 3);
}

/**
 * Verifies the generated catalog: every model offers the same non-empty locale set with one image per
 * locale, every image fits below the settings page with a lower-case SHA-256, and the file name and
 * commit-pinned download URL follow the upstream installer layout; short buffers report truncation.
 */
void testCatalog()
{
    using namespace RadProUpdate;
    assert(std::strlen(kSourceCommit) == 40);
    std::vector<std::string> firstLocales;
    for (const auto &model : models)
    {
        std::vector<std::string> locales;
        for (const auto &image : images)
        {
            if (std::strcmp(image.environment, model.environment) != 0)
            {
                continue;
            }
            assert(findImage(model, image.locale) == &image); // One image per model and locale.
            assert(image.size % 4 == 0 && image.size <= model.flashSize - 2048);
            assert(std::strlen(image.sha256) == 64);
            for (const char *c = image.sha256; *c; ++c)
            {
                assert((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'));
            }
            locales.emplace_back(image.locale);
        }
        assert(!locales.empty());
        if (firstLocales.empty())
        {
            firstLocales = locales;
        }
        assert(locales == firstLocales);
    }
    const auto *image = findImage(*findModel("Bosean FS-5000"), "de");
    assert(image);
    char buffer[kMaxDownloadUrlSize];
    assert(formatFilename(*image, buffer, sizeof(buffer)));
    assert(std::string(buffer) == std::string("radpro-bosean-fs5000-de-") + kVersion + ".bin");
    assert(formatDownloadUrl(*image, buffer, sizeof(buffer)));
    assert(std::string(buffer) == std::string("https://raw.githubusercontent.com/Gissio/radpro-installer/") + kSourceCommit +
                                      "/bosean-fs5000/firmware/radpro-bosean-fs5000-de-" + kVersion + ".bin");
    for (const auto &entry : images)
    {
        assert(formatDownloadUrl(entry, buffer, sizeof(buffer))); // kMaxDownloadUrlSize fits every image.
    }
    char small[16];
    assert(!formatFilename(*image, small, sizeof(small)));
    assert(std::strlen(small) == sizeof(small) - 1);
    assert(!formatDownloadUrl(*image, small, sizeof(small)));
}

/**
 * Verifies the staging write failure message: it names the byte offset, image size, errno with its text
 * (or that none was reported) and the LittleFS space; the worst-case values fit kStagingWriteErrorSize,
 * an overlong errno text is cut, and a short buffer reports truncation but stays NUL-terminated.
 */
void testStagingWriteError()
{
    using namespace RadProUpdate;
    char message[kStagingWriteErrorSize];
    assert(formatStagingWriteError(message, sizeof(message), 33792, 53248, 28, "No space left on device", 4096, 2097152));
    assert(std::string(message) ==
           "Staging write failed at byte 33792 of 53248 (errno 28: No space left on device; LittleFS 4096 of 2097152 bytes free).");
    assert(formatStagingWriteError(message, sizeof(message), 0, 53248, 0, "ignored", 2000000, 2097152));
    assert(std::string(message) == "Staging write failed at byte 0 of 53248 (no errno; LittleFS 2000000 of 2097152 bytes free).");
    assert(formatStagingWriteError(message, sizeof(message), 1, 2, 5, nullptr, 3, 4));
    assert(std::string(message) == "Staging write failed at byte 1 of 2 (errno 5: ; LittleFS 3 of 4 bytes free).");
    const std::string longText(100, 'x');
    assert(formatStagingWriteError(message, sizeof(message), 0xFFFFFFFFu, 0xFFFFFFFFu, -2147483647 - 1, longText.c_str(),
                                   0xFFFFFFFFu, 0xFFFFFFFFu));
    assert(std::string(message).find(std::string(40, 'x') + ";") != std::string::npos); // errno text capped at 40 chars.
    char small[24];
    assert(!formatStagingWriteError(small, sizeof(small), 33792, 53248, 28, "No space left on device", 4096, 2097152));
    assert(std::strlen(small) == sizeof(small) - 1);
}

/**
 * Verifies the bootloader serial trace: writes and reads appear as ">" / "<" with lower-case hex, a short read
 * keeps the bytes that arrived and adds "<timeout", a long exchange is cut with "..." inside the fixed buffer and
 * later entries are dropped, and clear() starts over.
 */
void testSerialTrace()
{
    using namespace RadProUpdate;
    SerialTrace trace;
    assert(std::string(trace.text()).empty());
    const uint8_t sync[] = {0x7f};
    const uint8_t ack[] = {0x79};
    const uint8_t getId[] = {0x02, 0xfd};
    const uint8_t reply[] = {0x79, 0x01, 0x04};
    trace.sent(sync, 1);
    trace.received(ack, 1);
    trace.sent(getId, 2);
    trace.received(reply, 3);
    trace.timeout();
    assert(std::string(trace.text()) == ">7f <79 >02fd <790104 <timeout");
    trace.clear();
    trace.received(nullptr, 0);
    trace.timeout();
    assert(std::string(trace.text()) == "< <timeout");
    trace.clear();
    trace.timeout();
    assert(std::string(trace.text()) == "<timeout");
    trace.clear();
    uint8_t block[256];
    for (size_t i = 0; i < sizeof(block); ++i)
    {
        block[i] = static_cast<uint8_t>(i);
    }
    trace.sent(block, sizeof(block));
    trace.received(ack, 1);
    const std::string cut(trace.text());
    assert(cut.size() < SerialTrace::kCapacity);
    assert(cut.compare(0, 7, ">000102") == 0);
    assert(cut.compare(cut.size() - 3, 3, "...") == 0);
    assert(cut.find('<') == std::string::npos); // Entries after the cut are dropped.
}

/**
 * Verifies the handshake failure message: it names the failed step (sync or chip ID with the expected product ID),
 * the serial trace or "none", and the USB adapter with its CH34x version or "unknown"; a full trace fits
 * kHandshakeErrorSize and a short buffer reports truncation.
 */
void testHandshakeError()
{
    using namespace RadProUpdate;
    char message[kHandshakeErrorSize];
    assert(formatHandshakeError(message, sizeof(message), false, 0x435, ">7f <timeout >7f <timeout >7f <timeout", 0x1a86, 0x7523, 0x31));
    assert(std::string(message) == "Bootloader did not answer the sync byte (57600 baud, 8E1). No erase was issued. "
                                   "Serial: >7f <timeout >7f <timeout >7f <timeout; USB adapter 1a86:7523 version 0x31.");
    assert(formatHandshakeError(message, sizeof(message), true, 0x435, ">7f <79 >02fd <1f", 0x1a86, 0x7523, 0));
    assert(std::string(message) == "Bootloader did not report chip ID 0x435. No erase was issued. "
                                   "Serial: >7f <79 >02fd <1f; USB adapter 1a86:7523 version unknown.");
    assert(formatHandshakeError(message, sizeof(message), true, 0x460, nullptr, 0, 0, 0));
    assert(std::string(message).find("Serial: none; USB adapter 0000:0000") != std::string::npos);
    const std::string fullTrace(SerialTrace::kCapacity - 1, 'f');
    assert(formatHandshakeError(message, sizeof(message), false, 0x435, fullTrace.c_str(), 0xffff, 0xffff, 0xff));
    char small[32];
    assert(!formatHandshakeError(small, sizeof(small), true, 0x435, ">7f", 0x1a86, 0x7523, 0x31));
    assert(std::strlen(small) == sizeof(small) - 1);
}

/**
 * Verifies when a failed update hands USB back: only after the worker finished, when a recovery is pending,
 * and once the USB connection of the upload is gone. The original connection keeps the retry available.
 */
void testRecoverySessionEnd()
{
    using RadProUpdate::recoverySessionEnded;
    assert(recoverySessionEnded(false, true, false));
    assert(!recoverySessionEnded(false, true, true));  // Retry is still possible.
    assert(!recoverySessionEnded(true, true, false));  // The worker still owns USB and the staged file.
    assert(!recoverySessionEnded(false, false, false)); // Unplugged without a failed update.
}

/**
 * Verifies the Rad Pro update catalog and the STM32 ROM bootloader protocol: unsupported models and
 * firmware versions are refused, every catalog image fits its model's flash and has a SHA-256, locale
 * lookups reject path traversal, identify() checks the product ID, connect() finds the ROM's frame format, extended and standard erase, write,
 * and read commands send the documented frames with XOR checksums, invalid addresses or lengths are
 * rejected before sending, no payload follows a NACK, and a missing ACK fails go().
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    using namespace RadProUpdate;
    assert(findModel("FNIRSI GC-01") == nullptr);
    assert(findModel("FNIRSI GC-03") == nullptr);
    assert(findModel("FS2011 (STM32F051C8)") == nullptr);
    assert(findModel("GQ GMC-800V2") == nullptr); // Rad Pro 3.2 names it separately; it uses a USB drive bootloader.
    testVersions();
    testSupportedFirmware();
    testCatalog();
    testStagingWriteError();
    testSerialTrace();
    testHandshakeError();
    testHandshakeFrameFormat();
    testRecoverySessionEnd();
    for (const auto &model : models)
    {
        const auto *image = findImage(model, "de");
        assert(image && image->size < model.flashSize - 2048);
        assert(image->size % 4 == 0 && std::strlen(image->sha256) == 64);
        assert(!findImage(model, "../en"));
        Fake io;
        Stm32Bootloader rom(io);
        io.replies = {0x79, 1, uint8_t(model.productId >> 8), uint8_t(model.productId), 0x79};
        assert(rom.identify(model.productId));
        assert(io.sent[0] == std::vector<uint8_t>({2, 0xfd}));
    }
    {
        Fake io; Stm32Bootloader rom(io);
        io.replies = {0x79, 1, 4, 0x35, 0x79};
        assert(!rom.identify(0x460)); // Wrong chip: identification fails without an erase.
        assert(io.sent.size() == 1);
    }
    {
        Fake io; Stm32Bootloader rom(io);
        io.replies = {0x79, 0x79};
        assert(rom.erasePage(0x12, true));
        assert(io.sent[0] == std::vector<uint8_t>({0x44, 0xbb}));
        assert(io.sent[1] == std::vector<uint8_t>({0, 0, 0, 0x12, 0x12}));
    }
    {
        Fake io; Stm32Bootloader rom(io);
        io.replies = {0x79, 0x79};
        assert(rom.erasePage(0x12, false));
        assert(io.sent[0] == std::vector<uint8_t>({0x43, 0xbc}));
        assert(io.sent[1] == std::vector<uint8_t>({0, 0x12, 0x12}));
        assert(!rom.erasePage(256, false));
    }
    {
        Fake io; Stm32Bootloader rom(io);
        uint8_t data[] = {1, 2, 3, 4};
        io.replies = {0x79, 0x79, 0x79};
        assert(rom.writeBlock(0x08000100, data, 4));
        assert(io.sent[1] == std::vector<uint8_t>({8, 0, 1, 0, 9}));
        assert(io.sent[2] == std::vector<uint8_t>({3, 1, 2, 3, 4, 7}));
        assert(!rom.writeBlock(0x08000001, data, 4));
        assert(!rom.writeBlock(0x08000000, data, 3));
        assert(!rom.writeBlock(0x08000000, data, 0));
        io.replies = {0x1f};
        assert(!rom.writeBlock(0x08000000, data, 4)); // No payload after NACK.
        assert(io.sent.size() == 4);
    }
    {
        Fake io; Stm32Bootloader rom(io);
        io.replies = {0x79, 0x79, 0x79, 1, 2, 3, 4};
        uint8_t data[4]{};
        assert(rom.readBlock(0x08000000, data, 4));
        assert(data[0] == 1 && data[3] == 4);
        assert(io.sent[2] == std::vector<uint8_t>({3, 0xfc}));
        assert(!rom.go(0x08000000)); // Missing ACK fails.
    }
    std::cout << "RadPro update policy and ROM protocol checks passed\n";
}
