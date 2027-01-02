#include "devices/boot_emm.h"

#include "core/state_archive.h"

static bool empty_disk(BootEmm& emm, unsigned kib)
{
    std::vector<std::uint8_t> expected(kib * 1024);
    const bool large = kib == 1024;
    expected[0xf00] = large ? 1 : 0;
    expected[0xf01] = expected[0xf02] = large ? 6 : 24;
    expected[0xf05] = large ? 4 : 5;
    expected[0xfff] = large ? 3 : 1;
    expected[0x1000] = 0x80;
    return emm.expanded() == large &&
        std::memcmp(expected.data(), emm.standard_data(), expected.size()) == 0;
}

int main()
{
    BootEmm emm(0);
    for (unsigned kib : {640u, 1024u, 640u}) {
        BootEmm fresh(kib);
        if (!empty_disk(fresh, kib)) return 6;
        emm.ipl_reset(kib);
        if (!empty_disk(emm, kib)) return 7;
        emm.standard_data()[0x1000] = 0x42;
        if (emm.take_activity() || emm.read(0) != 0) return 1;
        emm.write(0, 0x55);
        const auto last = (kib / 64 - 1) << 8;
        emm.select(last, 0xff);
        if (emm.read(0xff00) != 0) return 2;
        emm.write(0xff00, 0xaa);
        emm.ipl_reset(kib);
        if (emm.take_activity() || emm.read(0) != 0x55) return 3;
        emm.select(last, 0xff);
        if (emm.read(0xff00) != 0xaa) return 4;
        if (emm.standard_data()[0x1000] != 0x42) return 8;
        std::vector<std::uint8_t> payload;
        StateArchive save(payload, false);
        emm.snapshot(save);
        BootEmm restored(kib == 640 ? 1024 : 640);
        restored.set_capacity(kib);
        StateArchive load(payload, true);
        restored.snapshot(load);
        restored.ipl_reset(kib);
        if (!load.complete() || std::memcmp(emm.standard_data(), restored.standard_data(), kib*1024)) return 9;
        emm.initialize(kib);
        if (!empty_disk(emm, kib) || emm.take_activity()) return 10;
        emm.select(0x900, 0xff);
        emm.write(0xff00, 0x71);
        emm.initialize(kib);
        if (!empty_disk(emm, kib)) return 11;
        // Force initialization, including the upper 384 KiB, twice at the same size.
        emm.ipl_reset(kib);
        if (!empty_disk(emm, kib)) return 12;
        if (kib == 640) {
            emm.select(0xa00, 0);
            if (emm.read(0) != 0xff) return 5;
        }
    }
}
