#pragma once
#include <string>

// On-disk JSON cache shared by the album-art lookups and the fingerprint
// lookup. Backed by a single file under the XDG data dir (default
// $XDG_DATA_HOME or ~/.local/share, then "mpd-presence/cache.json"), so
// lookups stay warm across restarts instead of living only in RAM.
//
// A section maps cache keys to values:
//   - search  : MusicBrainz search results (JSON-encoded release list)
//   - cover   : cover-art existence checks ("true" / "false")
//   - fp      : Chromaprint fingerprints keyed by song URI
//
// Not thread-safe: the app runs the lookups from its single main thread.
//
// Lifecycle: call init_cache() once at startup (loads the file if present),
// get_entry()/set_entry() during lookups, and save_if_dirty() periodically
// and at shutdown. A failed save leaves the cache marked dirty so it is
// retried later.
namespace cache {

	// Directory holding the cache file (XDG data dir, with a HOME fallback).
	std::string cache_dir();
	std::string cache_file_path();

	// Parse 'path' if it exists and use it as the backing file from now on
	// (including for later saves). Missing or unreadable file -> start with
	// an empty cache. Call once at startup; the tests point this at a scratch
	// file to keep the real user cache untouched.
	void init_cache(const std::string& path);

	// Look up 'key' in 'section'. Returns false if not cached; on a hit,
	// stores the value in 'out'.
	bool get_entry(const std::string& section, const std::string& key, std::string& out);

	// Record a cache entry (overwrites) and mark the cache dirty.
	void set_entry(const std::string& section, const std::string& key, const std::string& value);

	// Write the cache to the backing file if anything changed since the last
	// save (temp file + rename, so a crash mid-write can't corrupt it).
	void save_if_dirty();

	// Whether anything is waiting to be saved.
	bool is_dirty();

} // namespace cache
