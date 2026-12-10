#include "album_art.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <thread>
#include <iostream>
#include <vector>
#include <cctype>
#include <string>
#include "logger.hpp"
#include "cache.hpp"
#include "util.hpp"

namespace {

	// MusicBrainz / AcoustID require a descriptive User-Agent with contact info,
	// or they may rate-limit or reject requests.
	constexpr const char* USER_AGENT =
		"MPD-Presence/1.0 (https://github.com/jayng9663/MPD-Presence)";

	size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* out)
	{
		size_t totalSize = size * nmemb;
		out->append(static_cast<char*>(contents), totalSize);
		return totalSize;
	}

	// Optimized URL encoding
	std::string url_encode(const std::string& input) {
		static const char* hex = "0123456789ABCDEF";
		std::string encoded;
		encoded.reserve(input.size() * 3); // worst case

		for (unsigned char c : input) {
			if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
				encoded += c;
			} else {
				encoded += '%';
				encoded += hex[c >> 4];
				encoded += hex[c & 15];
			}
		}

		return encoded;
	}

	// Encode/decode MusicBrainz search results for the on-disk cache
	// (JSON array of [releaseId, score] pairs).
	std::string encode_search_results(
			const std::vector<std::pair<std::string, double>>& results)
	{
		nlohmann::json arr = nlohmann::json::array();
		for (const auto& [id, score] : results)
			arr.push_back({id, score});
		return arr.dump();
	}

	std::vector<std::pair<std::string, double>> decode_search_results(const std::string& encoded)
	{
		std::vector<std::pair<std::string, double>> results;
		try {
			auto arr = nlohmann::json::parse(encoded);
			if (arr.is_array()) {
				for (const auto& e : arr)
					if (e.is_array() && e.size() == 2 && e[0].is_string() && e[1].is_number())
						results.emplace_back(e[0].get<std::string>(), e[1].get<double>());
			}
		} catch (const std::exception& e) {
			LOG_ERR("Corrupt cached search entry: " << e.what());
		}
		return results;
	}

	// Static curl handle for reuse
	static CURL* curl = nullptr;

	void init_curl() {
		if (!curl) {
			curl = curl_easy_init();
		}
	}

	std::string get_response(const std::string& url) {
		init_curl();
		std::string response;
		curl_easy_reset(curl);
		curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
		curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
		LOG_DEBUG("Making request to: " << url);
		CURLcode res = curl_easy_perform(curl);

		long httpCode = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
		LOG_DEBUG("HTTP response: " << httpCode
				<< "  body_size=" << response.size() << " bytes");

		if (res != CURLE_OK) {
			LOG_ERR("cURL request failed for URL: " << url
					<< " - HTTP " << httpCode
					<< " - Error: " << curl_easy_strerror(res));
			return {};
		}

		// Rate-limit (503) and other error bodies must not be parsed as a
		// real "no match" answer, or that answer would be cached for good
		if (httpCode < 200 || httpCode >= 300) {
			LOG_ERR("HTTP " << httpCode << " for URL: " << url);
			return {};
		}

		return response;
	}

} // anonymous namespace

// -- Pure JSON parsers (no network I/O), unit tested directly --

namespace {
	// Same name once case, width, spaces and punctuation are ignored. A name
	// that is nothing but punctuation has to match exactly.
	bool same_name(const std::string& a, const std::string& b)
	{
		const std::string na = util::normalize_name(a);
		const std::string nb = util::normalize_name(b);
		if (na.empty() || nb.empty()) return a == b;
		return na == nb;
	}

	// The release's title is the album tag, or the tag without trailing
	// bracketed text ("Title (TV anime OP theme)" -> "Title")
	bool title_matches(const nlohmann::json& release, const std::string& album)
	{
		if (!release.contains("title") || !release["title"].is_string()) return false;
		const std::string title = release["title"];
		return same_name(title, album) || same_name(title, util::strip_bracket_suffix(album));
	}

	// The artist tag is the release's whole artist credit ("A feat. B"), or
	// one of the credited artists by credited name, name or sort name
	bool artist_matches(const nlohmann::json& release, const std::string& artist)
	{
		if (!release.contains("artist-credit") || !release["artist-credit"].is_array())
			return false;

		std::string fullCredit;
		for (const auto& credit : release["artist-credit"]) {
			if (!credit.is_object()) continue;
			auto str = [&](const nlohmann::json& obj, const char* key) {
				return obj.contains(key) && obj[key].is_string()
					? obj[key].get<std::string>() : std::string{};
			};

			const std::string name = str(credit, "name");
			fullCredit += name + str(credit, "joinphrase");
			if (!name.empty() && same_name(name, artist)) return true;

			if (credit.contains("artist") && credit["artist"].is_object()) {
				const auto& a = credit["artist"];
				for (const char* key : {"name", "sort-name"}) {
					const std::string n = str(a, key);
					if (!n.empty() && same_name(n, artist)) return true;
				}
			}
		}
		return !fullCredit.empty() && same_name(fullCredit, artist);
	}
}

std::vector<std::pair<std::string, double>>
parse_release_ids_search(const std::string& json, double scoreThreshold,
		const std::string& artist, const std::string& album)
{
	std::vector<std::pair<std::string, double>> releaseIds;

	try {
		auto root = nlohmann::json::parse(json);

		if (!root.contains("releases") || !root["releases"].is_array()) {
			LOG_DEBUG("No 'releases' field in response");
			return releaseIds;
		}

		// Keep every release at or above the threshold: several often tie
		// (e.g. at 100), and the first one may have no cover art
		for (const auto& r : root["releases"]) {
			if (!r.contains("score") || !r["score"].is_number() ||
					!r.contains("id") || !r["id"].is_string())
				continue;
			const double s = r["score"];
			if (s < scoreThreshold) continue;

			// MusicBrainz scores are relative (its best result is always
			// 100) and the query matches titles that merely contain the
			// album, so check the release really is this album and artist
			if (!album.empty() && !title_matches(r, album)) {
				LOG_DEBUG("Skipping release " << r["id"].get<std::string>()
						<< ": title " << r.value("title", "") << " is not the album");
				continue;
			}
			if (!artist.empty() && !artist_matches(r, artist)) {
				LOG_DEBUG("Skipping release " << r["id"].get<std::string>()
						<< ": not credited to " << artist);
				continue;
			}

			releaseIds.emplace_back(r["id"].get<std::string>(), s);
		}

		// Best first; stable so ties keep MusicBrainz's order
		std::stable_sort(releaseIds.begin(), releaseIds.end(),
				[](const auto& a, const auto& b) { return a.second > b.second; });

		LOG_DEBUG("Found " << releaseIds.size() << " matches at or above score "
				<< scoreThreshold);

	} catch (const std::exception& e) {
		LOG_ERR("JSON parsing error: " << e.what());
	}

	return releaseIds;
}

std::vector<std::string>
parse_release_ids_fingerprint(const std::string& json, double minScore)
{
	std::vector<std::string> releaseIds;

	try {
		auto root = nlohmann::json::parse(json);

		if (!root.contains("results") || !root["results"].is_array()) {
			LOG_DEBUG("No valid results found in AcoustID response");
			return releaseIds;
		}

		// Results come best match first. Take the releases of every result
		// that is confident enough, so a top result without releases doesn't
		// end the search, and a weak match can't pick the wrong cover.
		for (const auto& result : root["results"]) {
			if (!result.contains("score") || !result["score"].is_number()) continue;
			const double score = result["score"];
			if (score < minScore) {
				LOG_DEBUG("Skipping AcoustID result with score " << score
						<< " (below " << minScore << ")");
				continue;
			}
			if (!result.contains("releases") || !result["releases"].is_array()) continue;

			LOG_DEBUG("AcoustID result with score " << score << " has "
					<< result["releases"].size() << " releases");

			for (const auto& r : result["releases"]) {
				if (!r.contains("id") || !r["id"].is_string()) continue;
				std::string id = r["id"];
				if (std::find(releaseIds.begin(), releaseIds.end(), id) != releaseIds.end())
					continue; // the same release often appears under several results
				LOG_DEBUG("Added release ID: " << id);
				releaseIds.push_back(std::move(id));
			}
		}

		if (releaseIds.empty()) LOG_DEBUG("No releases in confident AcoustID results");

	} catch (const std::exception& e) {
		LOG_ERR("JSON parsing error in AcoustID: " << e.what());
	}

	return releaseIds;
}

namespace {
	// MusicBrainz allows one request per second; a second search right after
	// the first (the bracket-less retry) would otherwise get a 503
	void wait_for_musicbrainz()
	{
		using clock = std::chrono::steady_clock;
		static constexpr auto MIN_GAP = std::chrono::milliseconds(1100);
		static clock::time_point last{};

		const auto next = last + MIN_GAP;
		if (const auto now = clock::now(); now < next)
			std::this_thread::sleep_for(next - now);
		last = clock::now();
	}
}

std::string build_search_query(
		const std::string& artist,
		const std::string& album,
		const std::string& date)
{
	// Escape query syntax first: a '"' in a title would otherwise end the
	// quoted phrase early and the search would find nothing.
	// Artist and album are required (+): MusicBrainz scores its best result
	// 100 whatever it is, so with an optional album, an album it doesn't
	// know would match some other release by the artist. The date is only
	// a preference: file tags often hold just a year or the original date.
	std::string query =
		"+artist:\"" + util::lucene_escape(artist) + "\" "
		"+release:\"" + util::lucene_escape(album) + "\"";
	if (!date.empty()) query += " date:" + util::lucene_escape(date);
	return query;
}

// MusicBrainz search with caching
std::vector<std::pair<std::string, double>> json_get_release_ids_search(
		const std::string& artist,
		const std::string& album,
		const std::string& date,
		double scoreThreshold)
{
	// "mb3:": the query and result format changed (date optional, every
	// match kept), so entries saved by older versions are ignored
	std::string cache_key = "mb3:" + artist + ":" + album + ":" + date;

	// Check if result is cached (on-disk JSON cache)
	std::string cached;
	if (cache::get_entry("search", cache_key, cached)) {
		LOG_DEBUG("Using cached MusicBrainz results for: " << cache_key);
		return decode_search_results(cached);
	}

	std::string url =
		"https://musicbrainz.org/ws/2/release/?query=" +
		url_encode(build_search_query(artist, album, date)) + "&fmt=json";

	wait_for_musicbrainz();
	std::string response = get_response(url);
	if (response.empty()) {
		LOG_ERR("Empty response from MusicBrainz for: " << url);
		return {};
	}

	// Only a well-formed search result is a definitive answer worth caching
	const auto root = nlohmann::json::parse(response, nullptr, false);
	if (root.is_discarded() || !root.is_object() || !root.contains("releases")) {
		LOG_ERR("Unexpected MusicBrainz response for: " << url);
		return {};
	}

	auto releaseIds = parse_release_ids_search(response, scoreThreshold, artist, album);

	// Cache result
	cache::set_entry("search", cache_key, encode_search_results(releaseIds));
	return releaseIds;
}

std::vector<std::string> json_get_release_ids_fingerprint(
		int duration,
		const std::string& fingerprint,
		const std::string& acoustid_api)
{
	std::string url =
		"https://api.acoustid.org/v2/lookup?client=" + acoustid_api +
		"&meta=releaseids&duration=" + std::to_string(duration) +
		"&fingerprint=" + fingerprint;

	std::string response = get_response(url);
	if (response.empty()) {
		LOG_ERR("Empty response from AcoustID for: " << url);
		return {};
	}

	return parse_release_ids_fingerprint(response);
}

// Cover Art Archive
bool cover_art_exists(const std::string& id)
{
	return image_exists(get_album_art_url(id));
}

bool image_exists(const std::string& art_url)
{
	// Check cache first (on-disk JSON cache)
	std::string cached;
	if (cache::get_entry("cover", art_url, cached)) {
		LOG_DEBUG("Using cached cover art check for: " << art_url
				<< " (result: " << cached << ")");
		return cached == "true";
	}

	LOG_DEBUG("Checking cover art existence at URL: " << art_url);

	CURL* curl = curl_easy_init();
	if (!curl) return false;

	curl_easy_setopt(curl, CURLOPT_URL, art_url.c_str());
	curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);

	CURLcode res = curl_easy_perform(curl);
	long code = 0;
	if (res == CURLE_OK) {
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
	}

	curl_easy_cleanup(curl);

	bool exists = (res == CURLE_OK && code == 200);
	// Only cache definitive answers, so a network error or 5xx doesn't
	// hide this album's art until restart
	if (code == 200 || code == 404) cache::set_entry("cover", art_url, exists ? "true" : "false");
	LOG_DEBUG("Cover art check for " << art_url
			<< " returned: " << (exists ? "true" : "false")
			<< " (HTTP " << code << ")");
	return exists;
}

std::string get_album_art_url(const std::string& id)
{
	return "https://coverartarchive.org/release/" + id + "/front-500";
}

std::string get_release_page_url(const std::string& id)
{
	return "https://musicbrainz.org/release/" + id;
}

std::string get_release_group_art_url(const std::string& id)
{
	return "https://coverartarchive.org/release-group/" + id + "/front-500";
}

std::string get_release_group_page_url(const std::string& id)
{
	return "https://musicbrainz.org/release-group/" + id;
}

AlbumUrls get_album_urls_mbid(
		const std::string& releaseId,
		const std::string& releaseGroupId)
{
	LOG_DEBUG("Starting tag lookup with release: " << releaseId
			<< ", release group: " << releaseGroupId);

	AlbumUrls result = {};

	if (!releaseId.empty() && cover_art_exists(releaseId)) {
		result.cover_url = get_album_art_url(releaseId);
		result.page_url  = get_release_page_url(releaseId);
	} else if (!releaseGroupId.empty() &&
			image_exists(get_release_group_art_url(releaseGroupId))) {
		// This exact release has no art, but another release in its group might
		result.cover_url = get_release_group_art_url(releaseGroupId);
		result.page_url  = releaseId.empty()
			? get_release_group_page_url(releaseGroupId)
			: get_release_page_url(releaseId);
	} else {
		LOG_DEBUG("No valid cover art found for tagged IDs");
		return {};
	}

	LOG_INFO("Found album art URL: " << result.cover_url);
	LOG_INFO("Found release page URL: " << result.page_url);
	return result;
}

AlbumUrls get_album_urls_search(
		const std::string& artist,
		const std::string& album,
		const std::string& date,
		double score)
{
	LOG_DEBUG("Starting search for artist: " << artist 
			<< ", album: " << album << ", date: " << date);

	auto releases = json_get_release_ids_search(artist, album, date, score);

	// Tags often add text MusicBrainz's title lacks, e.g. "Title (TV anime
	// OP theme)" or "Title [Remastered]": retry once without it
	if (releases.empty()) {
		const std::string shortAlbum = util::strip_bracket_suffix(album);
		if (shortAlbum != album) {
			LOG_DEBUG("No match, retrying search with album: " << shortAlbum);
			releases = json_get_release_ids_search(artist, shortAlbum, date, score);
		}
	}

	LOG_DEBUG("Found " << releases.size() << " releases from MusicBrainz");

	AlbumUrls result = {};

	for (const auto& [id, _] : releases) {
		LOG_DEBUG("Checking cover art for release ID: " << id);
		if (cover_art_exists(id)) {
			result.cover_url = get_album_art_url(id);
			result.page_url = get_release_page_url(id);
			LOG_INFO("Found album art URL: " << result.cover_url);
			LOG_INFO("Found release page URL: " << result.page_url);
			return result;
		}
	}

	LOG_DEBUG("No valid cover art found for search query");
	return {};
}

AlbumUrls get_album_urls_fingerprint(
		int duration,
		const std::string& fingerprint,
		const std::string& acoustid_api)
{
	LOG_DEBUG("Starting fingerprint lookup with duration: " << duration 
			<< ", fingerprint: " << fingerprint.substr(0, 10) << "...");

	auto releases = json_get_release_ids_fingerprint(duration, fingerprint, acoustid_api);

	LOG_DEBUG("Found " << releases.size() << " releases from AcoustID");

	AlbumUrls result = {};

	for (const auto& id : releases) {
		LOG_DEBUG("Checking cover art for release ID: " << id);
		if (cover_art_exists(id)) {
			result.cover_url = get_album_art_url(id);
			result.page_url = get_release_page_url(id);
			LOG_INFO("Found album art URL: " << result.cover_url);
			LOG_INFO("Found release page URL: " << result.page_url);
			return result;
		}
	}

	LOG_DEBUG("No valid cover art found for fingerprint");
	return {};
}
