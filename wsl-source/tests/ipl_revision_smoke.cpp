#include "core/ipl_revision.h"
#include <array>
#include <algorithm>
#include <iostream>

int main() {
    std::array<std::uint8_t, 32768> rom{};
    const auto check = [&](std::string text, bool valid) {
        rom.fill(0);
        std::copy(text.begin(), text.end(), rom.begin() + 0x7fe0);
        return ipl_revision(rom.data(), rom.size()) == (valid ? text : "");
    };
    if (!check("IPL_COMPAT r569", true) || !check("IPL_COMPAT r1", true) ||
        !check("IPL_COMPAT r999999999", true)) return 1;
    for (const auto* invalid : {"", "IPL_COMPAT r0", "IPL_COMPAT r0569", "IPL_COMPAT r1000000000",
            "IPL_COMPAT r569x", "IPL_COMPAT r569 ", "IPL_COMPAT r-1", "IPL_COMPAT r"})
        if (!check(invalid, false)) return 2;
    check("IPL_COMPAT r569", true);
    rom.back() = 1;
    if (!ipl_revision(rom.data(), rom.size()).empty()) return 3;
    if (!ipl_revision(rom.data(), rom.size()-1).empty() || !ipl_revision(nullptr, rom.size()).empty()) return 4;
    for (auto version : {std::array<unsigned,3>{0,1,630}, {0,0,0}, {255,255,65535}, {1,2,256}}) {
        rom.fill(0);
        std::copy_n("IPL_COMPAT",10,rom.begin()+0x7fe0);
        auto* field=rom.data()+0x7fe0;
        field[10]=version[0];field[11]=version[1];field[12]=version[2]&255;field[13]=version[2]>>8;
        const auto expected="IPL_COMPAT "+std::to_string(version[0])+"."+std::to_string(version[1])+"."+std::to_string(version[2]);
        if(ipl_revision(rom.data(),rom.size())!=expected)return 5;
        for(unsigned i=14;i<32;++i){field[i]=1;if(!ipl_revision(rom.data(),rom.size()).empty())return 6;field[i]=0;}
        field[0]='X';if(!ipl_revision(rom.data(),rom.size()).empty())return 7;
    }
    std::cout << "IPL revision legacy/binary strict-field cases PASS\n";
}
