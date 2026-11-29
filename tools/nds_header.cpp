
#include <array>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

// The DS stores these numbers in little-endian format.

template <std::size_t N>
uint32_t read32(const std::array<unsigned char, N>& data,
                std::size_t offset) {
    return uint32_t(data[offset])
         | (uint32_t(data[offset + 1]) << 8)
         | (uint32_t(data[offset + 2]) << 16)
         | (uint32_t(data[offset + 3]) << 24);
}


int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: nds_header.exe <ROM path>\n";
        return 1;
    }

    std::ifstream rom(argv[1], std::ios::binary);
    if (!rom) {
        std::cerr << "Could not open ROM.\n";
        return 1;
    }

    std::array<unsigned char, 96> header{};

    if (!rom.read(reinterpret_cast<char*>(header.data()),
                  header.size())) {
        std::cerr << "Could not read ROM header.\n";
        return 1;
    }

    std::string title(header.begin(), header.begin() + 12);
    title.resize(title.find('\0'));
    while (!title.empty() && title.back() == ' ')
        title.pop_back();

    std::string gameCode(header.begin() + 12,
                         header.begin() + 16);

    std::cout << "DS ROM Header\n";
    std::cout << "----------------------\n";
    std::cout << "Title: " << title << "\n";
    std::cout << "Game code: " << gameCode << "\n";
    std::cout << "ROM revision: "
              << unsigned(header[0x1E]) << "\n\n";

    std::cout << std::hex << std::uppercase;

    std::cout << "ARM9 ROM offset: 0x"
              << read32(header, 0x20) << "\n";
    std::cout << "ARM9 entry address: 0x"
              << read32(header, 0x24) << "\n";
    std::cout << "ARM9 size: 0x"
              << read32(header, 0x2C) << "\n\n";

    std::cout << "ARM7 ROM offset: 0x"
              << read32(header, 0x30) << "\n";
    std::cout << "ARM7 entry address: 0x"
              << read32(header, 0x34) << "\n";
    std::cout << "ARM7 size: 0x"
              << read32(header, 0x3C) << "\n";

    
    std::cout << "\n--- RAM Load Addresses ---\n";

    std::cout << "ARM9 RAM address: 0x"
              << read32(header, 0x28) << "\n";

    std::cout << "ARM7 RAM address: 0x"
              << read32(header, 0x38) << "\n";

    std::cout << "\n--- File System ---\n";

    std::cout << "FNT offset: 0x"
              << read32(header, 0x40) << "\n";
    std::cout << "FNT size: 0x"
              << read32(header, 0x44) << "\n";

    std::cout << "FAT offset: 0x"
              << read32(header, 0x48) << "\n";
    std::cout << "FAT size: 0x"
              << read32(header, 0x4C) << "\n";

    std::cout << "\n--- Executable Overlays ---\n";

    std::cout << "ARM9 overlay offset: 0x"
              << read32(header, 0x50) << "\n";
    std::cout << "ARM9 overlay table size: 0x"
              << read32(header, 0x54) << "\n";

    std::cout << "ARM7 overlay offset: 0x"
              << read32(header, 0x58) << "\n";
    std::cout << "ARM7 overlay table size: 0x"
              << read32(header, 0x5C) << "\n";
          
    // Inspect the ARM9 overlay table.
    const uint32_t overlayOffset = read32(header, 0x50);
    const uint32_t overlaySize = read32(header, 0x54);
    const uint32_t fatSize = read32(header, 0x4C);

    std::cout << "\n--- ARM9 Overlay Records ---\n";

    if (overlaySize == 0) {
        std::cout << "No ARM9 overlays found.\n";
    } else {
        if (overlaySize % 32 != 0) {
            std::cerr << "Invalid overlay table size.\n";
            return 1;
        }

        rom.seekg(0, std::ios::end);
        const std::streamoff romBytes = rom.tellg();

        if (romBytes < 0 ||
            uint64_t(overlayOffset) + overlaySize >
                uint64_t(romBytes)) {
            std::cerr << "Overlay table exceeds ROM size.\n";
            return 1;
        }

        const uint32_t count = overlaySize / 32;
        const uint32_t fatEntries = fatSize / 8;

        std::cout << std::dec;
        std::cout << "Overlay count: " << count << "\n";
        std::cout << "FAT entry count: " << fatEntries << "\n\n";

        rom.seekg(overlayOffset, std::ios::beg);

        for (uint32_t i = 0; i < count; ++i) {
            std::array<unsigned char, 32> entry{};

            if (!rom.read(
                    reinterpret_cast<char*>(entry.data()),
                    entry.size())) {
                std::cerr << "Could not read overlay entry.\n";
                return 1;
            }

            const uint32_t id = read32(entry, 0x00);
            const uint32_t ram = read32(entry, 0x04);
            const uint32_t size = read32(entry, 0x08);
            const uint32_t bss = read32(entry, 0x0C);
            const uint32_t fileId = read32(entry, 0x18);
            const uint32_t flags = read32(entry, 0x1C);

            std::cout << std::dec
                      << "Overlay " << i
                      << " | ID: " << id
                      << " | File ID: " << fileId;

            std::cout << std::hex << std::uppercase
                      << " | RAM: 0x" << ram
                      << " | Size: 0x" << size
                      << " | BSS: 0x" << bss
                      << " | Flags: 0x" << flags
                      << "\n";

            if (fileId >= fatEntries) {
                std::cout
                    << "  WARNING: Invalid FAT file ID!\n";
            }
        }
    }

    return 0;
}
