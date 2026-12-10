#include "doctest.h"
#include "util.hpp"

TEST_CASE("split_trim: basic comma list") {
	auto out = util::split_trim("a, b ,c", ',');
	REQUIRE(out.size() == 3);
	CHECK(out[0] == "a");
	CHECK(out[1] == "b");
	CHECK(out[2] == "c");
}

TEST_CASE("split_trim: empty input yields empty vector") {
	CHECK(util::split_trim("", ',').empty());
}

TEST_CASE("split_trim: only whitespace yields empty vector") {
	CHECK(util::split_trim("   ", ',').empty());
}

TEST_CASE("split_trim: drops empty items from consecutive delimiters") {
	auto out = util::split_trim("a,,b,", ',');
	REQUIRE(out.size() == 2);
	CHECK(out[0] == "a");
	CHECK(out[1] == "b");
}

TEST_CASE("split_trim: trims tabs as well as spaces") {
	auto out = util::split_trim("\tfoo\t,  bar  ", ',');
	REQUIRE(out.size() == 2);
	CHECK(out[0] == "foo");
	CHECK(out[1] == "bar");
}

TEST_CASE("split_trim: single item, no delimiter present") {
	auto out = util::split_trim("fingerprint", ',');
	REQUIRE(out.size() == 1);
	CHECK(out[0] == "fingerprint");
}

TEST_CASE("split_trim: real-world album art method order config value") {
	auto out = util::split_trim("fingerprint,search", ',');
	REQUIRE(out.size() == 2);
	CHECK(out[0] == "fingerprint");
	CHECK(out[1] == "search");
}

TEST_CASE("split_trim: real-world ignore-list with leading slash paths") {
	auto out = util::split_trim(" /ASMR , /Podcasts/News ", ',');
	REQUIRE(out.size() == 2);
	CHECK(out[0] == "/ASMR");
	CHECK(out[1] == "/Podcasts/News");
}

TEST_CASE("join: empty, single and multiple items") {
	CHECK(util::join({}, ", ") == "");
	CHECK(util::join({"a"}, ", ") == "a");
	CHECK(util::join({"a", "b", "c"}, ", ") == "a, b, c");
}

TEST_CASE("year_from_date: full date, year only, and non-date input") {
	CHECK(util::year_from_date("2008-08-14") == "2008");
	CHECK(util::year_from_date("2008") == "2008");
	CHECK(util::year_from_date("") == "");
	CHECK(util::year_from_date("08") == "08");
	CHECK(util::year_from_date("Unknown") == "Unknown");
}

TEST_CASE("fit_discord_text: short text is unchanged, empty stays empty") {
	CHECK(util::fit_discord_text("", 128) == "");
	CHECK(util::fit_discord_text("ab", 128) == "ab");
	CHECK(util::fit_discord_text("碧天伴走", 128) == "碧天伴走");
}

TEST_CASE("fit_discord_text: one character is padded to two") {
	CHECK(util::fit_discord_text("X", 128) == "X​");
	CHECK(util::fit_discord_text("碧", 128) == "碧​");
}

TEST_CASE("fit_discord_text: exactly maxLen is kept, one more is cut with an ellipsis") {
	const std::string exact(128, 'a');
	CHECK(util::fit_discord_text(exact, 128) == exact);

	const std::string over(129, 'a');
	CHECK(util::fit_discord_text(over, 128) == std::string(127, 'a') + "…");
}

TEST_CASE("fit_discord_text: counts characters, not bytes, and never splits one") {
	// 128 three-byte CJK characters = 384 bytes but only 128 characters
	std::string cjk;
	for (int i = 0; i < 128; ++i) cjk += "業";
	CHECK(util::fit_discord_text(cjk, 128) == cjk);

	std::string longer = cjk + "業";
	std::string expected;
	for (int i = 0; i < 127; ++i) expected += "業";
	CHECK(util::fit_discord_text(longer, 128) == expected + "…");
}

TEST_CASE("fit_discord_text: emoji count as two units (UTF-16 surrogate pair)") {
	std::string emoji;
	for (int i = 0; i < 3; ++i) emoji += "🎵"; // 6 units
	CHECK(util::fit_discord_text(emoji, 6) == emoji);
	// maxLen 5: room for 4 units before the ellipsis -> two emoji
	CHECK(util::fit_discord_text(emoji, 5) == "🎵🎵…");
}

TEST_CASE("path_in_folder: matches the folder and anything inside it") {
	CHECK(util::path_in_folder("/music/ASMR/track.flac", "/music/ASMR"));
	CHECK(util::path_in_folder("/music/ASMR/sub/track.flac", "/music/ASMR"));
	CHECK(util::path_in_folder("/music/ASMR", "/music/ASMR"));
	CHECK(util::path_in_folder("/music/ASMR/track.flac", "/music/ASMR/"));
}

TEST_CASE("path_in_folder: a folder whose name only starts the same doesn't match") {
	CHECK_FALSE(util::path_in_folder("/music/ASMR Collection/track.flac", "/music/ASMR"));
	CHECK_FALSE(util::path_in_folder("/music/ASMRtrack.flac", "/music/ASMR"));
	CHECK_FALSE(util::path_in_folder("/music/Other/track.flac", "/music/ASMR"));
	CHECK_FALSE(util::path_in_folder("/mus", "/music"));
}

TEST_CASE("path_in_folder: non-ASCII folder names") {
	const std::string dir = "/home/user/Music/音楽・Live";
	CHECK(util::path_in_folder(dir + "/a.flac", dir));
	CHECK_FALSE(util::path_in_folder(dir + " 2/a.flac", dir));
}

TEST_CASE("lucene_escape: plain text is unchanged") {
	CHECK(util::lucene_escape("") == "");
	CHECK(util::lucene_escape("David Bowie") == "David Bowie");
	CHECK(util::lucene_escape("亜咲花") == "亜咲花");
}

TEST_CASE("lucene_escape: quotes and backslashes can't break out of a phrase") {
	CHECK(util::lucene_escape(R"("Heroes")") == R"(\"Heroes\")");
	CHECK(util::lucene_escape(R"(a\b)") == R"(a\\b)");
}

TEST_CASE("lucene_escape: every query syntax character is escaped") {
	CHECK(util::lucene_escape("+-&|!(){}[]^\"~*?:\\/") ==
			R"(\+\-\&\|\!\(\)\{\}\[\]\^\"\~\*\?\:\\\/)");
	CHECK(util::lucene_escape("2020-10-14") == R"(2020\-10\-14)");
	CHECK(util::lucene_escape("AC/DC: Live!") == R"(AC\/DC\: Live\!)");
}
