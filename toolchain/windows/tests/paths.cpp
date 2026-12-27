// Names that are not ASCII and paths over 260 characters, through std::filesystem
// and through the narrow C and POSIX functions that the engine uses.
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <windows.h>

namespace fs = std::filesystem;

static int failures;

static void check(bool passed, const char* what)
{
    std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what);
    failures += !passed;
}

// Create, stat, read, list and delete a file with the narrow functions.
static bool narrow(const std::string& folder, const std::string& name)
{
    const std::string path = folder + "/" + name;
    const int descriptor = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
    if (descriptor < 0)
        return false;
    bool passed = write(descriptor, "abc", 3) == 3;
    close(descriptor);

    struct stat status;
    passed = passed && stat(path.c_str(), &status) == 0 && status.st_size == 3;
    char text[4] = {};
    if (FILE* file = fopen(path.c_str(), "rb"))
    {
        passed = passed && fread(text, 1, 3, file) == 3 && !strcmp(text, "abc");
        fclose(file);
    }

    bool listed = false;
    if (DIR* directory = opendir(folder.c_str()))
    {
        while (const dirent* entry = readdir(directory))
            listed |= name == entry->d_name;
        closedir(directory);
    }
    return passed && listed && unlink(path.c_str()) == 0;
}

static bool wide(const fs::path& path)
{
    {
        std::ofstream output(path, std::ios::binary);
        output << "abc";
    }
    std::ifstream input(path, std::ios::binary);
    std::string text;
    input >> text;
    return text == "abc" && fs::file_size(path) == 3;
}

int main() try
{
    check(GetACP() == 65001, "the manifest selects UTF-8 for narrow strings");
    const fs::path root = fs::current_path() / "path-test";
    fs::remove_all(root);
    fs::create_directories(root);
    check(wide(root / u8"\u0416\u0443\u043a \u00e9 \u65e5\u672c.txt"), "std::filesystem, name not ASCII");
    check(narrow("path-test", "ascii.txt"), "narrow, ASCII");
    check(narrow("path-test", "\xC3\xA9.txt"), "narrow, Latin");
    check(narrow("path-test", "\xD0\x96\xD1\x83\xD0\xBA.ltx"), "narrow, Cyrillic");
    check(narrow("path-test", "\xE6\x97\xA5.ltx"), "narrow, Japanese");

    std::string deep = "path-test";
    for (char letter = 'a'; letter < 'i'; ++letter)
        deep += "/" + std::string(40, letter);
    fs::create_directories(fs::current_path() / deep);
    check(wide(fs::current_path() / deep / "file.txt"), "std::filesystem, path over 260 characters");
    check(narrow(deep, "file.ltx"), "narrow, path over 260 characters");
    fs::remove_all(root);
    std::printf("failures=%d\n", failures);
    return failures;
}
catch (const std::exception& error)
{
    std::printf("FAIL  exception: %s\n", error.what());
    return 1;
}
