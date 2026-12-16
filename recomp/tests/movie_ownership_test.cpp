#include "input_movie.hpp"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <type_traits>
namespace { int failures = 0; }
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "failed at line %d: %s\n", __LINE__, #test); ++failures; } } while (0)
void test_movies() {
    namespace fs = std::filesystem;
    const auto dir = fs::current_path() / "movie-ownership-regression";
    fs::remove_all(dir); fs::create_directories(dir);
    const auto utf8 = (dir / fs::path(u8"session-é.qir")).u8string();
    const std::string path(utf8.begin(), utf8.end());
    std::array<std::uint8_t, 512> eeprom; eeprom.fill(0x37);
    qilin::sys2::Inputs initial, chosen;
    initial.in0 = 0x7fff; initial.adc[1] = 63;
    {
        qilin::movie::Writer writer;
        CHECK(writer.open(path, eeprom, initial));
        chosen = initial; chosen.leta[0] = 250; chosen.adc[1] = 12;
        CHECK(writer.frame(1, chosen));
        chosen.leta[0] = 5; chosen.in1 = 0xb0;
        CHECK(writer.frame(2, chosen));
        CHECK(writer.finish(3));
    }
    qilin::movie::Reader reader;
    CHECK(reader.load(path) && !reader.interrupted() && reader.duration() == 3);
    CHECK(reader.eeprom() == eeprom && !reader.version().empty());
    qilin::sys2::Inputs got;
    reader.apply(0, got); CHECK(got.in0 == 0x7fff && got.adc[1] == 63);
    reader.apply(1, got); CHECK(got.leta[0] == 250 && got.adc[1] == 12);
    reader.apply(2, got); CHECK(got.leta[0] == 5 && got.in1 == 0xb0);
    { qilin::movie::Writer duplicate; CHECK(!duplicate.open(path, eeprom, initial)); }
    CHECK(reader.load(path));   // exclusive creation preserved the original
    const auto interrupted = (dir / "interrupted.qir").string();
    { qilin::movie::Writer writer; CHECK(writer.open(interrupted, eeprom, initial)); CHECK(writer.frame(1, chosen)); }
    CHECK(reader.load(interrupted) && reader.interrupted() && reader.duration() == 2);
    { std::ofstream tail(interrupted, std::ios::binary | std::ios::app); tail << 'F' << "short"; }
    CHECK(reader.load(interrupted) && reader.interrupted() && reader.duration() == 2);
    const auto damaged = (dir / "damaged.qir").string();
    fs::copy_file(fs::path(std::u8string(path.begin(), path.end())), damaged);
    { std::fstream file(damaged, std::ios::binary | std::ios::in | std::ios::out); file.seekp(580); file.put('X'); }
    CHECK(!reader.load(damaged) && reader.error().find("checksum") != std::string::npos);
    CHECK(reader.version().empty() && reader.duration() == 0 && !reader.interrupted());
    CHECK((reader.eeprom() == std::array<std::uint8_t, 512>{}));
    CHECK(!reader.load((dir / "missing.qir").string()) && reader.version().empty());
    CHECK(reader.error().find("missing.qir: no such input recording") != std::string::npos);
    { std::ofstream(dir / "not-a-movie.qir", std::ios::binary) << "not a recording"; }
    CHECK(!reader.load((dir / "not-a-movie.qir").string()) && reader.error().find("not-a-movie.qir: not an APB input recording") != std::string::npos);
    CHECK(reader.load(path) && reader.version() == qilin::movie::build_version());
    const auto order = (dir / "order.qir").string();
    { qilin::movie::Writer writer; CHECK(writer.open(order, eeprom, initial)); CHECK(!writer.frame(2, chosen)); }
    CHECK(reader.load(order) && reader.interrupted());
    fs::remove_all(dir);
}
int main() {
    CHECK(!std::is_copy_constructible_v<qilin::movie::Writer>);
    CHECK(!std::is_copy_assignable_v<qilin::movie::Writer>);
    test_movies();
    return failures ? 1 : 0;
}
