#include "../src/Player/CacheFileStamp.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>
namespace fs = std::filesystem;
int main() {
    struct Temp {
        fs::path path;
        ~Temp() { std::error_code ec; fs::remove_all(path, ec); }
    } temp{fs::temp_directory_path() / ("yamusic-file-stamp-" + std::to_string(std::random_device{}()))};
    assert(fs::create_directory(temp.path));
    auto file = temp.path / "audio.flac";
    auto replacement = temp.path / "replacement.flac";
    auto write = [](const fs::path &p, const char *bytes) {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out.write(bytes, 4); out.close(); assert(out);
    };
    assert(!CacheFileStamp::read(file.c_str()));
    assert(!CacheFileStamp::read(temp.path.c_str()));
    write(file, "abcd");
    const auto time = fs::last_write_time(file);
    const auto original = CacheFileStamp::read(file.c_str());
    assert(original && CacheFileStamp::read(file.c_str()) == original);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    write(file, "efgh"); fs::last_write_time(file, time);
    assert(fs::file_size(file) == 4 && fs::last_write_time(file) == time);
    const auto changed = CacheFileStamp::read(file.c_str());
    assert(changed && changed != original);
    write(replacement, "ijkl"); fs::last_write_time(replacement, time);
    fs::remove(file); fs::rename(replacement, file);
    assert(fs::file_size(file) == 4 && fs::last_write_time(file) == time);
    const auto replaced = CacheFileStamp::read(file.c_str());
    assert(replaced && replaced != changed);
    assert(replaced->volume != changed->volume || replaced->identity != changed->identity);
#ifndef _WIN32
    auto symlink = temp.path / "link.flac";
    fs::create_symlink(file, symlink);
    assert(!CacheFileStamp::read(symlink.c_str()));
#endif
}
