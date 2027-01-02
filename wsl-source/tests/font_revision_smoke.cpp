#include "core/font_revision.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
int main(int argc, char** argv) {
    const std::string abc = "abc";
    if (rom_identity::sha256(nullptr, 0) != "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") return 1;
    if (rom_identity::sha256(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()) !=
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") return 2;
    const std::string multi = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    if (rom_identity::sha256(reinterpret_cast<const uint8_t*>(multi.data()), multi.size()) !=
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") return 3;
    std::vector<uint8_t> unknown(262144);
    if (!font_revision(nullptr, 262144).empty() || !font_revision(unknown.data(), unknown.size()).empty() ||
        !font_revision(unknown.data(), unknown.size()-1).empty()) return 4;
    // Optional private fixtures are outside the repository, including a renamed file.
    for (int i = 1; i + 1 < argc; i += 2) {
        std::ifstream file(argv[i], std::ios::binary);
        if (!file) return 5;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
        if (font_revision(bytes.data(), bytes.size()) != argv[i+1]) return 6;
        bytes.back() ^= 1;
        if (!font_revision(bytes.data(), bytes.size()).empty()) return 7;
        std::cout << argv[i+1] << " identified; changed bytes rejected as an identity\n";
    }
}
