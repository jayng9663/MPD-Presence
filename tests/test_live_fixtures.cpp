#include "doctest.h"
#include "album_art.hpp"
#include "higurashi_track.hpp"

// Opt-in integration/smoke test: actually calls the real AcoustID,
// MusicBrainz, and Cover Art Archive APIs using the genuine fingerprint and
// metadata cloned from a real local track (see fixtures/higurashi_track.hpp
// for provenance -- only tags + fingerprint were extracted, never the audio
// file itself).
//
// Disabled by default (network access, external services, not deterministic
// CI material). Enable with:
//   cmake -DMPD_PRESENCE_ENABLE_LIVE_TESTS=ON ..
//
// This exercises the exact same production code path main.cpp uses when a
// track changes: get_album_urls_fingerprint() / get_album_urls_search().

#ifdef MPD_PRESENCE_ENABLE_LIVE_TESTS

TEST_CASE("LIVE: get_album_urls_fingerprint resolves real cover art end-to-end") {
	using namespace fixtures::higurashi;

	// "2jFwlOUpO2" is the public demo AcoustID client key already shipped in
	// include/config.hpp.example -- not a secret.
	auto urls = get_album_urls_fingerprint(DURATION_SECONDS, FINGERPRINT, "2jFwlOUpO2");

	CHECK_FALSE(urls.cover_url.empty());
	CHECK_FALSE(urls.page_url.empty());
	if (!urls.cover_url.empty())
		CHECK(urls.cover_url.find("coverartarchive.org") != std::string::npos);
	if (!urls.page_url.empty())
		CHECK(urls.page_url.find("musicbrainz.org/release/") != std::string::npos);
}

TEST_CASE("LIVE: get_album_urls_search resolves the same track via text search") {
	using namespace fixtures::higurashi;

	// MusicBrainz titles this release just "I believe what you said". The
	// file's ALBUM tag adds "(TVアニメ…OPテーマ)", and since every search
	// term must match (AND), searching with the full tag finds nothing.
	auto urls = get_album_urls_search(ARTIST, "I believe what you said", DATE, 100.0);

	// This track has four releases tied at score 100 and the first one has
	// no cover art, so this only succeeds because every tied release is
	// checked, not just the first.
	CHECK_FALSE(urls.cover_url.empty());
	if (!urls.page_url.empty())
		CHECK(urls.page_url.find("musicbrainz.org/release/") != std::string::npos);
}

#endif // MPD_PRESENCE_ENABLE_LIVE_TESTS
