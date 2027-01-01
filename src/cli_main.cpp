#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include "file_cli.hpp"
#include <clocale>

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    const auto cp = GetConsoleOutputCP();
    if (cp) SetConsoleOutputCP(CP_UTF8);
    struct Restore { UINT cp; ~Restore() { if (cp) SetConsoleOutputCP(cp); } } restore{cp};
#else
int main(int argc, char** argv) {
    std::setlocale(LC_CTYPE, "");
    if (MB_CUR_MAX == 1) std::setlocale(LC_CTYPE, "C.UTF-8");
#endif
    try {
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) args.push_back(ur::pathUtf8(argv[i]));
        auto cli = ur::parseCliArgs(args, ur::presetCli(args, ur::executablePresets(argv[0])), false);
        return ur::runFiles(cli);
    } catch (const std::exception& e) {
        ur::cliWrite(true, std::string("error: ") + e.what() + "\n");
        return 2;
    }
}
