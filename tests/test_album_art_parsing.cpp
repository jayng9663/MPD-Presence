#include "doctest.h"
#include "album_art.hpp"
#include "fixture_loader.hpp"

// These tests exercise the real JSON-parsing logic (parse_release_ids_search /
// parse_release_ids_fingerprint) against *real* AcoustID / MusicBrainz
// responses captured for a genuine local track (see tests/fixtures/
// higurashi_track.hpp for details + provenance). No network access happens
// here -- the responses were saved to disk ahead of time, so these tests
// run fully offline and deterministically.

TEST_CASE("parse_release_ids_fingerprint: real AcoustID lookup response") {
	auto json = read_fixture("acoustid_lookup_higurashi.json");
	auto ids = parse_release_ids_fingerprint(json);

	// Two results (scores 0.94 and 0.80) both pass the default 0.7 minimum.
	// The second one only repeats releases of the first, so after removing
	// duplicates the 8 release IDs of the top result remain, in order.
	REQUIRE(ids.size() == 8);
	CHECK(ids[0] == "fb267625-79d7-481a-ac6b-fcc9a10dd397");
	CHECK(ids[1] == "0b9c7235-a4f2-455c-a9e1-a879c79c3105");
	CHECK(ids[4] == "8682a143-8583-4918-970f-a67d63a246bc");
	CHECK(ids[7] == "f270992e-efcc-4976-8679-fb8c60213316");
}

TEST_CASE("parse_release_ids_fingerprint: results below the minimum score are skipped") {
	auto json = read_fixture("acoustid_lookup_higurashi.json");
	CHECK(parse_release_ids_fingerprint(json, 0.95).empty());
	CHECK(parse_release_ids_fingerprint(json, 0.9).size() == 8);
}

TEST_CASE("parse_release_ids_fingerprint: a top result without releases doesn't end the search") {
	auto ids = parse_release_ids_fingerprint(R"({"status":"ok","results":[
		{"id":"rec-a","score":0.99},
		{"id":"rec-b","score":0.90,"releases":[{"id":"rel-1"},{"id":"rel-2"}]},
		{"id":"rec-c","score":0.85,"releases":[{"id":"rel-2"},{"id":"rel-3"}]},
		{"id":"rec-d","score":0.20,"releases":[{"id":"rel-wrong"}]}
	]})");
	REQUIRE(ids.size() == 3);
	CHECK(ids[0] == "rel-1");
	CHECK(ids[1] == "rel-2");
	CHECK(ids[2] == "rel-3");
}

TEST_CASE("parse_release_ids_fingerprint: empty/garbage JSON yields no IDs") {
	CHECK(parse_release_ids_fingerprint("").empty());
	CHECK(parse_release_ids_fingerprint("not json").empty());
	CHECK(parse_release_ids_fingerprint(R"({"status":"ok","results":[]})").empty());
}

TEST_CASE("parse_release_ids_search: real MusicBrainz search response, threshold 100") {
	auto json = read_fixture("musicbrainz_search_higurashi.json");
	auto matches = parse_release_ids_search(json, 100.0);

	// The real response has four releases tied at score 100. All of them
	// are kept, in response order, so get_album_urls_search() can move past
	// fb267625... (no art on the Cover Art Archive, HTTP 404) to 8682a143...
	// (has art).
	REQUIRE(matches.size() == 4);
	CHECK(matches[0].first == "fb267625-79d7-481a-ac6b-fcc9a10dd397");
	CHECK(matches[1].first == "8682a143-8583-4918-970f-a67d63a246bc");
	CHECK(matches[2].first == "6ae55a42-cbd5-470c-870d-da61c1d9590f");
	CHECK(matches[3].first == "f270992e-efcc-4976-8679-fb8c60213316");
	for (const auto& m : matches)
		CHECK(m.second == doctest::Approx(100.0));
}

TEST_CASE("parse_release_ids_search: threshold above every candidate yields no match") {
	auto json = read_fixture("musicbrainz_search_higurashi.json");
	auto matches = parse_release_ids_search(json, 101.0);
	CHECK(matches.empty());
}

TEST_CASE("parse_release_ids_search: lower threshold returns every match, best first") {
	auto json = read_fixture("musicbrainz_search_higurashi.json");
	// Real fixture: four at 100, one at 52, five at 47
	auto matches = parse_release_ids_search(json, 40.0);
	REQUIRE(matches.size() == 10);
	CHECK(matches[0].second == doctest::Approx(100.0));
	CHECK(matches[4].second == doctest::Approx(52.0));
	CHECK(matches[9].second == doctest::Approx(47.0));
	for (size_t i = 1; i < matches.size(); ++i)
		CHECK(matches[i - 1].second >= matches[i].second);
}

TEST_CASE("parse_release_ids_search: out-of-order scores are sorted, ties keep their order") {
	auto matches = parse_release_ids_search(R"({"releases":[
		{"id":"low","score":90},
		{"id":"tie-a","score":100},
		{"id":"tie-b","score":100},
		{"id":"below","score":10}
	]})", 50.0);
	REQUIRE(matches.size() == 3);
	CHECK(matches[0].first == "tie-a");
	CHECK(matches[1].first == "tie-b");
	CHECK(matches[2].first == "low");
}

TEST_CASE("parse_release_ids_search: missing 'releases' field is handled gracefully") {
	CHECK(parse_release_ids_search(R"({"count":0,"offset":0})", 50.0).empty());
}

TEST_CASE("parse_release_ids_search: only releases with the album's title and artist are kept") {
	auto json = read_fixture("musicbrainz_search_higurashi.json");

	// Without a score threshold, the fixture also has "I Believe What You
	// Said" by Sati Akura (52) and 亜咲花's "Open your eyes" etc. (47):
	// wrong artist and wrong title, both rejected.
	auto matches = parse_release_ids_search(json, 0.0, "亜咲花", "I believe what you said");
	REQUIRE(matches.size() == 4);
	CHECK(matches[0].first == "fb267625-79d7-481a-ac6b-fcc9a10dd397");
	CHECK(matches[3].first == "f270992e-efcc-4976-8679-fb8c60213316");

	// The file's real tag has extra bracketed text: still the same album
	auto withTag = parse_release_ids_search(json, 0.0, "亜咲花",
		"I believe what you said (TVアニメ「ひぐらしのなく頃に 業」 OPテーマ)");
	CHECK(withTag.size() == 4);

	// Artist matched by sort name, title matched ignoring case
	CHECK(parse_release_ids_search(json, 0.0, "Asaka", "I BELIEVE WHAT YOU SAID").size() == 4);

	// Same title, other artist
	auto other = parse_release_ids_search(json, 0.0, "Sati Akura", "I believe what you said");
	REQUIRE(other.size() == 1);
	CHECK(other[0].first.starts_with("aef80889"));
}

TEST_CASE("parse_release_ids_search: a title that only contains the album is rejected") {
	const std::string json = R"({"releases":[
		{"id":"best-of","score":100,"title":"The Best of 2019",
		 "artist-credit":[{"name":"Artist","artist":{"name":"Artist","sort-name":"Artist"}}]},
		{"id":"best","score":80,"title":"BEST",
		 "artist-credit":[{"name":"Artist","artist":{"name":"Artist","sort-name":"Artist"}}]}
	]})";
	auto matches = parse_release_ids_search(json, 0.0, "Artist", "Best");
	REQUIRE(matches.size() == 1);
	CHECK(matches[0].first == "best");
}

TEST_CASE("parse_release_ids_search: artist tag can be the whole credit or one credited artist") {
	const std::string json = R"({"releases":[
		{"id":"duo","score":100,"title":"Album",
		 "artist-credit":[{"name":"A","joinphrase":" feat. "},{"name":"B"}]}
	]})";
	CHECK(parse_release_ids_search(json, 0.0, "A feat. B", "Album").size() == 1);
	CHECK(parse_release_ids_search(json, 0.0, "B", "Album").size() == 1);
	CHECK(parse_release_ids_search(json, 0.0, "C", "Album").empty());
}
