// The cache of compiled code (src/ir/ObjectCache.h): what is taken from it, what is compiled
// again, and that no state of the directory changes what a design does.

#include <doctest/doctest.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/BuildId.h"
#include "ir/Jit.h"
#include "ir/ObjectCache.h"

using namespace clotho;
namespace fs = std::filesystem;

namespace {

// A directory of its own for each test, removed at the end.
struct TempDir {
    fs::path path;

    TempDir()
      : path(fs::temp_directory_path() / test::detail::unique_stem()) {}
    ~TempDir() {
        std::error_code ec;
        fs::permissions(path, fs::perms::owner_all, ec);
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&)            = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::string cache() const {
        return (path / "cache").string();
    }
};

std::vector<fs::path> objects(const std::string& dir) {
    std::vector<fs::path> files;
    if (fs::is_directory(dir)) {
        for (const auto& entry : fs::directory_iterator(dir)) {
            if (entry.path().filename().string().starts_with("llvmcache-")) {
                files.push_back(entry.path());
            }
        }
    }
    return files;
}

struct Run {
    int         code = 0;
    std::string out;
    std::string err;
    // Modules found in the cache and modules of the design, or -1 if no cache was used.
    int found   = -1;
    int modules = -1;
};

std::string read_all(std::FILE* f) {
    std::fflush(f);
    std::rewind(f);
    std::string text;
    char        buf[512];
    size_t      n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        text.append(buf, n);
    }
    std::fclose(f);
    return text;
}

Run run(std::string_view source, ir::SimulationConfig config) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    config.stats |= static_cast<uint32_t>(ir::Stat::Parallel);
    std::FILE* const out = std::tmpfile();
    std::FILE* const err = std::tmpfile();
    REQUIRE(out != nullptr);
    REQUIRE(err != nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(out), fileno(stdout));
    dup2(fileno(err), fileno(stderr));
    Run result;
    result.code = ir::run_jit(*r.module, nullptr, config, {}, loc_resolver(r));
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);
    result.out             = read_all(out);
    result.err              = read_all(err);
    const std::string& text = result.err;
    const std::string  mark = "PARALLEL_STAT cache: ";
    if (const size_t at = text.find(mark); at != std::string::npos) {
        REQUIRE(std::sscanf(text.c_str() + at + mark.size(), "%d of %d", &result.found, &result.modules) == 2);
    }
    return result;
}

// The cache in `dir`, or null if it cannot be used.
std::shared_ptr<const ir::ObjectCache> open(const std::string& dir, uint64_t max_bytes = ir::ObjectCache::kMaxBytes) {
    auto cache = ir::ObjectCache::open(dir, max_bytes);
    if (!cache) {
        llvm::consumeError(cache.takeError());
        return nullptr;
    }
    return std::make_shared<const ir::ObjectCache>(std::move(*cache));
}

Run run(std::string_view source, const std::string& cache) {
    ir::SimulationConfig config;
    config.object_cache = open(cache);
    return run(source, config);
}

// Two modules, so an edit of one leaves the other's code as it is.
std::string design(std::string_view a, std::string_view b) {
    return std::format(R"(
module first(input logic [7:0] x, output logic [7:0] y);
  always_comb y = {};
endmodule
module second(input logic [7:0] x, output logic [7:0] y);
  always_comb y = {};
endmodule
module top;
  logic [7:0] x = 5, y, z;
  first  f(.x, .y);
  second s(.x, .y(z));
  initial #1 $display("%0d %0d", y, z);
endmodule
)",
                       a,
                       b);
}

} // namespace

TEST_CASE("object cache: this build has an ID") {
    // Without one the cache is never used, which nothing else would show.
    CHECK(ir::build_id().size() >= 16);
    CHECK(ir::build_id() == ir::build_id());
}

TEST_CASE("object cache: a second run compiles nothing and prints the same") {
    const TempDir     dir;
    const std::string source = design("x + 8'd1", "x + 8'd2");
    const Run         first  = run(source, dir.cache());
    CHECK(first.out == "6 7\n");
    CHECK(first.found == 0);
    REQUIRE(first.modules >= 3);
    const Run second = run(source, dir.cache());
    CHECK(second.out == "6 7\n");
    CHECK(second.found == second.modules);
}

TEST_CASE("object cache: an edit compiles the module it changes and not the other") {
    const TempDir dir;
    const Run     before = run(design("x + 8'd1", "x + 8'd2"), dir.cache());
    CHECK(before.out == "6 7\n");
    const Run after = run(design("x + 8'd1", "x + 8'd3"), dir.cache());
    CHECK(after.out == "6 8\n");
    // Root holds the state of every module, so an edit may change it too.
    CHECK(after.found >= after.modules - 2);
    CHECK(after.found < after.modules);
}

TEST_CASE("object cache: code compiled with other options is not used") {
    const TempDir        dir;
    const std::string    source = design("x + 8'd1", "x + 8'd2");
    ir::SimulationConfig config;
    config.object_cache = open(dir.cache());
    CHECK(run(source, config).found == 0);
    config.o3        = true;
    const Run other = run(source, config);
    CHECK(other.found == 0);
    CHECK(other.out == "6 7\n");
    CHECK(run(source, config).found == other.modules);
}

TEST_CASE("object cache: a damaged object is compiled again and replaced") {
    const std::string source = design("x + 8'd1", "x + 8'd2");
    for (const std::string_view damage : { "flipped", "short", "empty", "swapped" }) {
        CAPTURE(damage);
        const TempDir               dir;
        const Run                   first = run(source, dir.cache());
        const std::vector<fs::path> files = objects(dir.cache());
        REQUIRE(files.size() == static_cast<size_t>(first.modules));
        if (damage == "swapped") {
            // Each file is whole, but holds what belongs to another key.
            fs::rename(files[0], dir.path / "held");
            for (size_t i = 1; i < files.size(); ++i) {
                fs::rename(files[i], files[i - 1]);
            }
            fs::rename(dir.path / "held", files.back());
        }
        for (const fs::path& file : files) {
            if (damage == "flipped") {
                std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary);
                f.seekg(static_cast<std::streamoff>(fs::file_size(file) / 2));
                const char c = static_cast<char>(f.get());
                f.seekp(-1, std::ios::cur);
                f.put(static_cast<char>(c ^ 1));
            } else if (damage == "short") {
                fs::resize_file(file, fs::file_size(file) - 1);
            } else if (damage == "empty") {
                fs::resize_file(file, 0);
            }
        }
        const Run again = run(source, dir.cache());
        CHECK(again.out == "6 7\n");
        CHECK(again.found == 0);
        CHECK(run(source, dir.cache()).found == first.modules);
    }
}

TEST_CASE("object cache: a directory that cannot be used does not stop a run") {
    const std::string source = design("x + 8'd1", "x + 8'd2");
    const TempDir     dir;
    fs::create_directories(dir.path);
    SUBCASE("a file is in its place") {
        std::ofstream(dir.cache()) << "x";
    }
#if !defined(_WIN32)
    SUBCASE("other users can write to it") {
        fs::create_directory(dir.cache());
        fs::permissions(dir.cache(), fs::perms::owner_all | fs::perms::others_write);
    }
#endif
    const Run r = run(source, dir.cache());
    CHECK(r.code == 0);
    CHECK(r.out == "6 7\n");
    CHECK(r.found == -1);
    CHECK(objects(dir.cache()).empty());
}

#if !defined(_WIN32)
TEST_CASE("object cache: only its user can read it") {
    const TempDir dir;
    run(design("x", "x"), dir.cache());
    CHECK((fs::status(dir.cache()).permissions() & fs::perms::all) == fs::perms::owner_all);
    for (const fs::path& file : objects(dir.cache())) {
        CHECK((fs::status(file).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
    }
}

TEST_CASE("object cache: a read-only directory does not stop a run") {
    if (geteuid() == 0) {
        return; // Root can write to it anyway.
    }
    const TempDir dir;
    fs::create_directories(dir.cache());
    const std::string source    = design("x + 8'd1", "x + 8'd2");
    const auto        read_only = [&] {
        fs::permissions(dir.cache(), fs::perms::owner_read | fs::perms::owner_exec);
        const Run r = run(source, dir.cache());
        fs::permissions(dir.cache(), fs::perms::owner_all);
        CHECK(r.code == 0);
        CHECK(r.out == "6 7\n");
        return r;
    };
    CHECK(read_only().found == 0);
    CHECK(objects(dir.cache()).empty());
    // What is in it is still used.
    const Run stored = run(source, dir.cache());
    CHECK(read_only().found == stored.modules);
}
#endif

TEST_CASE("object cache: the least recently used objects are removed beyond the limit") {
    const TempDir dir;
    fs::create_directories(dir.path);
    const auto cache = open(dir.cache(), 2500);
    REQUIRE(cache != nullptr);
    const std::vector<char> object(1000, 'x');
    const auto              key = [](uint8_t n) { return ir::ObjectCache::Key{ n }; };
    for (uint8_t n = 0; n < 4; ++n) {
        cache->store(key(n), object);
    }
    // Last used in the order 1, 2, 3, 0. All are read once before that, since a system may
    // update a file's time of access by itself only at the first read.
    REQUIRE(objects(dir.cache()).size() == 4);
    for (const uint8_t n : { 0, 1, 2, 3, 1, 2, 3, 0 }) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(cache->find(key(n)).has_value());
    }
    cache->prune(std::chrono::seconds(0));
    CHECK_FALSE(cache->find(key(1)).has_value());
    CHECK_FALSE(cache->find(key(2)).has_value());
    CHECK(cache->find(key(3)).has_value());
    CHECK(cache->find(key(0)).has_value());
}

TEST_CASE("object cache: a run that adds objects keeps the directory within its limit") {
    const TempDir dir;
    fs::create_directories(dir.path);
    const std::vector<char> object(1 << 20, 'x');
    const auto              cache = open(dir.cache(), 1 << 20);
    REQUIRE(cache != nullptr);
    cache->store(ir::ObjectCache::Key{ 1 }, object);
    cache->store(ir::ObjectCache::Key{ 2 }, object);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    ir::SimulationConfig config;
    config.object_cache = cache;
    CHECK(run(design("x", "x"), config).found == 0);
    CHECK_FALSE(cache->find(ir::ObjectCache::Key{ 1 }).has_value());
    CHECK_FALSE(cache->find(ir::ObjectCache::Key{ 2 }).has_value());
    CHECK_FALSE(objects(dir.cache()).empty());
}

TEST_CASE("object cache: tier-up recompiles code that came from the cache") {
    // The input changes at every step, so both compilations of the blocks run.
    constexpr std::string_view source = R"(
module inc(input logic [7:0] a, output logic [7:0] y);
  always_comb y = a + 8'd1;
endmodule
module top;
  logic [7:0] x = 0, y0, y1;
  inc u0(.a(x), .y(y0));
  inc u1(.a(y0), .y(y1));
  initial for (int i = 0; i < 6; i++) begin
    x = i * 5;
    #1 $display("%0d %0d %0d", x, y0, y1);
  end
endmodule
)";
    const TempDir              dir;
    ir::SimulationConfig       config;
    config.object_cache   = open(dir.cache());
    config.tier_up_after  = 0;
    config.tier_up_stress = true;
    config.stats          = static_cast<uint32_t>(ir::Stat::TierUp);
    for (const bool cached : { false, true }) {
        CAPTURE(cached);
        const Run r = run(source, config);
        CHECK(r.out == "0 1 2\n5 6 7\n10 11 12\n15 16 17\n20 21 22\n25 26 27\n");
        CHECK(r.found == (cached ? r.modules : 0));
        CHECK(r.err.find("installed after step") != std::string::npos);
        CHECK(r.err.find("alternations") != std::string::npos);
        CHECK(r.err.find("tier-up: 0 alternations") == std::string::npos);
    }
}
