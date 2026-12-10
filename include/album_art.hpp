#pragma once

#include <string>
#include <vector>
#include <utility>

// Album Cover + Page url
struct AlbumUrls {
	std::string cover_url;
	std::string page_url;
};

// Searches MusicBrainz for the release; if nothing matches, retries once
// with trailing bracketed text removed from the album. date may be empty.
AlbumUrls get_album_urls_search(
		const std::string& artist,
		const std::string& album,
		const std::string& date,
		double score);

AlbumUrls get_album_urls_fingerprint(
		int duration,
		const std::string& fingerprint,
		const std::string& acoustid_api);

// Uses MusicBrainz IDs from the file's tags (MUSICBRAINZ_ALBUMID /
// MUSICBRAINZ_RELEASEGROUPID); falls back to the release group's art when the
// release itself has none. Either ID may be empty.
AlbumUrls get_album_urls_mbid(
		const std::string& releaseId,
		const std::string& releaseGroupId);

// MusicBrainz search query (before URL encoding): artist and album must
// match, the date (may be empty) only ranks matching releases first
std::string build_search_query(
		const std::string& artist,
		const std::string& album,
		const std::string& date);

// MusicBrainz search
std::vector<std::pair<std::string, double>>
json_get_release_ids_search(
		const std::string& artist,
		const std::string& album,
		const std::string& date,
		double score = 90.0);

// AcoustID fingerprint
std::vector<std::string>
json_get_release_ids_fingerprint(
		int duration,
		const std::string& fingerprint,
		const std::string& acoustid_api);

// -- Pure JSON parsers (no network I/O) --
//
// These contain the actual parsing logic used by json_get_release_ids_search()
// / json_get_release_ids_fingerprint() above, split out so they can be unit
// tested directly against captured real API responses without making any
// network calls.

// Parses a MusicBrainz /ws/2/release/ search response and returns every
// release scoring at or above scoreThreshold, best first (ties keep the
// response order). When album / artist are given, a release is only kept
// if its title is the album (or the album without trailing bracketed text)
// and it is credited to the artist, ignoring case, width, spaces and
// punctuation.
std::vector<std::pair<std::string, double>>
parse_release_ids_search(const std::string& json, double scoreThreshold,
		const std::string& artist = {}, const std::string& album = {});

// Parses an AcoustID /v2/lookup response and returns the release IDs of
// every result scoring at least minScore (0..1), best result first, without
// duplicates.
std::vector<std::string>
parse_release_ids_fingerprint(const std::string& json, double minScore = 0.7);

// Cover Art Archive / MusicBrainz URL helpers
bool cover_art_exists(const std::string& id);
bool image_exists(const std::string& url);
std::string get_album_art_url(const std::string& id);
std::string get_release_page_url(const std::string& id);
std::string get_release_group_art_url(const std::string& id);
std::string get_release_group_page_url(const std::string& id);
