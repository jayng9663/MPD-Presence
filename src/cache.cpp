#include "cache.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "logger.hpp"

namespace {

	using json = nlohmann::json;

	namespace fs = std::filesystem;

	// Whole cache document: { "section": { "key": "value", ... }, ... }
	json g_root = json::object();

	std::string g_path;
	bool g_dirty = false;

	// Default backing path: $XDG_DATA_HOME (or ~/.local/share) / mpd-presence / cache.json
	std::string default_path()
	{
		std::string base;

		if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
			base = xdg;
		} else if (const char* home = std::getenv("HOME"); home && *home) {
			base = std::string(home) + "/.local/share";
		}

		if (base.empty()) return {}; // no usable base -> cache disabled

		return base + "/mpd-presence/cache.json";
	}

	void load(const std::string& path)
	{
		g_root = json::object();

		std::ifstream in(path);
		if (!in) {
			LOG_DEBUG("No existing cache file at " << path << " — starting empty");
			return;
		}

		try {
			json parsed = json::parse(in);
			if (parsed.is_object()) g_root = std::move(parsed);
			else LOG_WARN("Cache file is not a JSON object — starting empty");
		} catch (const std::exception& e) {
			// Corrupt or half-written file: start fresh rather than crash;
			// the next save_if_dirty() will replace it.
			LOG_WARN("Failed to parse cache file " << path << ": " << e.what()
					<< " — starting empty");
			g_root = json::object();
		}
	}

} // anonymous namespace

namespace cache {

	std::string cache_dir()
	{
		std::string file = cache_file_path();
		if (file.empty()) return {};
		std::error_code ec;
		return fs::path(file).parent_path().string();
	}

	std::string cache_file_path()
	{
		if (g_path.empty()) g_path = default_path();
		return g_path;
	}

	void init_cache(const std::string& path)
	{
		g_path = path;
		load(g_path);
		LOG_DEBUG("Cache initialized at " << g_path
				<< " (" << g_root.size() << " sections)");
	}

	bool get_entry(const std::string& section, const std::string& key, std::string& out)
	{
		auto sit = g_root.find(section);
		if (sit == g_root.end() || !sit->is_object()) return false;

		auto kit = sit->find(key);
		if (kit == sit->end() || !kit->is_string()) return false;

		out = kit->get<std::string>();
		return true;
	}

	void set_entry(const std::string& section, const std::string& key, const std::string& value)
	{
		if (!g_root.contains(section) || !g_root[section].is_object())
			g_root[section] = json::object();

		g_root[section][key] = value;
		g_dirty = true;
	}

	void save_if_dirty()
	{
		if (!g_dirty) return;

		const std::string path = cache_file_path();
		if (path.empty()) {
			LOG_WARN("No writable cache path (XDG_DATA_HOME/HOME unset) — cache not saved");
			return;
		}

		std::error_code ec;
		fs::create_directories(fs::path(path).parent_path(), ec);
		if (ec) {
			LOG_WARN("Could not create cache directory: " << ec.message());
			return; // stays dirty, retried later
		}

		// Write to a temp file and rename, so a crash mid-write can't leave
		// a truncated cache.json behind.
		const std::string tmp = path + ".tmp";
		{
			std::ofstream out(tmp, std::ios::trunc);
			if (!out) {
				LOG_WARN("Could not open cache temp file " << tmp);
				return; // stays dirty, retried later
			}
			out << g_root.dump(2);
			if (!out) {
				LOG_WARN("Failed writing cache file " << tmp);
				return; // stays dirty, retried later
			}
		}

		fs::rename(tmp, path, ec);
		if (ec) {
			LOG_WARN("Could not rename cache file into place: " << ec.message());
			return; // stays dirty, retried later
		}

		g_dirty = false;
		LOG_DEBUG("Saved cache to " << path);
	}

	bool is_dirty()
	{
		return g_dirty;
	}

} // namespace cache
