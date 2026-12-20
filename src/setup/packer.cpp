// packer.exe <folder> <out>: packs the files of a folder into the payload that the setup program carries.
#include <cstdio>
#include "setup/payload.h"

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::fputs("Usage: packer <folder> <out>\n", stderr);
        return 2;
    }
    std::string error;
    if (atom::setup::writePayload(argv[1], argv[2], error)) return 0;
    std::fprintf(stderr, "packer: %s\n", error.c_str());
    return 1;
}
