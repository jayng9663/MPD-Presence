#include "doctest.h"
#include "cache.hpp"

#include <filesystem>
#include <fstream>

// Points the cache at a scratch file in the build directory so these tests
// never touch the real ~/.local/share/mpd-presence/cache.json.
namespace {
	std::string scratch_path()
	{
		return std::filesystem::temp_directory_path() / "mpd-presence-cache-test.json";
	}
}

TEST_CASE("cache: miss on unknown section/key") {
	cache::init_cache(scratch_path());
	std::string out;
	CHECK_FALSE(cache::get_entry("search", "nope", out));
	CHECK_FALSE(cache::get_entry("nope", "x", out));
}

TEST_CASE("cache: set/get round-trip persists to disk and reloads") {
	const auto path = scratch_path();
	std::error_code ec;
	std::filesystem::remove(path, ec);

	cache::init_cache(path);
	CHECK_FALSE(cache::is_dirty());

	cache::set_entry("cover", "https://example.com/front-500", "true");
	cache::set_entry("search", "mb:Artist:Album:2008", R"([["rel-id",100.0]])");
	CHECK(cache::is_dirty());

	cache::save_if_dirty();
	CHECK_FALSE(cache::is_dirty());
	CHECK(std::filesystem::exists(path));

	// Reload from disk in the same process (simulates a restart)
	cache::init_cache(path);

	std::string out;
	REQUIRE(cache::get_entry("cover", "https://example.com/front-500", out));
	CHECK(out == "true");

	REQUIRE(cache::get_entry("search", "mb:Artist:Album:2008", out));
	CHECK(out == R"([["rel-id",100.0]])");
}

TEST_CASE("cache: overwrite existing key") {
	cache::init_cache(scratch_path());
	cache::set_entry("fp", "song.mp3", "fp-value");
	cache::set_entry("fp", "song.mp3", "fp-value-2");

	std::string out;
	REQUIRE(cache::get_entry("fp", "song.mp3", out));
	CHECK(out == "fp-value-2");
}

TEST_CASE("cache: corrupt file starts empty instead of crashing") {
	const auto path = scratch_path();
	{
		std::ofstream out(path, std::ios::trunc);
		out << "{ this is not json";
	}

	cache::init_cache(path);
	std::string v;
	CHECK_FALSE(cache::get_entry("cover", "anything", v));

	// And it recovers: new entries save fine over the corrupt file
	cache::set_entry("cover", "k", "true");
	cache::save_if_dirty();

	cache::init_cache(path);
	REQUIRE(cache::get_entry("cover", "k", v));
	CHECK(v == "true");
}

TEST_CASE("cache: save_if_dirty is a no-op when clean") {
	const auto path = scratch_path();
	std::error_code ec;
	std::filesystem::remove(path, ec);

	cache::init_cache(path);
	cache::save_if_dirty(); // clean -> must not create the file
	CHECK_FALSE(std::filesystem::exists(path));
}
