#include "util.hpp"
#include <sstream>
#include <cctype>
#include <string_view>
#include <utility>

namespace util {

	std::vector<std::string> split_trim(const std::string& input, char delim) {
		std::vector<std::string> result;
		std::istringstream iss(input);
		std::string item;

		while (std::getline(iss, item, delim)) {
			const auto start = item.find_first_not_of(" \t");
			if (start == std::string::npos) continue; // all whitespace / empty

			const auto end = item.find_last_not_of(" \t");
			result.push_back(item.substr(start, end - start + 1));
		}

		return result;
	}

	std::string join(const std::vector<std::string>& items, const std::string& sep) {
		std::string result;
		for (size_t i = 0; i < items.size(); ++i) {
			if (i > 0) result += sep;
			result += items[i];
		}
		return result;
	}

	std::string year_from_date(const std::string& date) {
		if (date.size() < 4) return date;
		for (size_t i = 0; i < 4; ++i)
			if (!std::isdigit(static_cast<unsigned char>(date[i]))) return date;
		return date.substr(0, 4);
	}

	bool path_in_folder(const std::string& path, const std::string& dir) {
		std::string_view d = dir;
		while (d.size() > 1 && d.back() == '/') d.remove_suffix(1);
		if (d == "/") return path.starts_with('/');
		if (!path.starts_with(d)) return false;
		return path.size() == d.size() || path[d.size()] == '/';
	}

	std::string lucene_escape(const std::string& text) {
		static constexpr std::string_view SPECIAL = "+-&|!(){}[]^\"~*?:\\/";
		std::string out;
		out.reserve(text.size());
		for (char c : text) {
			if (SPECIAL.find(c) != std::string_view::npos) out += '\\';
			out += c;
		}
		return out;
	}

	std::string strip_bracket_suffix(const std::string& title) {
		static constexpr std::pair<std::string_view, std::string_view> PAIRS[] = {
			{"(", ")"}, {"[", "]"}, {"\uFF08", "\uFF09"}, {"\u3010", "\u3011"},
		};

		auto rtrim = [](std::string_view v) {
			while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.remove_suffix(1);
			return v;
		};

		std::string_view rest = rtrim(title);
		bool any = false;
		for (bool stripped = true; stripped;) {
			stripped = false;
			for (const auto& [open, close] : PAIRS) {
				if (!rest.ends_with(close)) continue;

				// Walk back to the matching opener. UTF-8 never matches a
				// multi-byte bracket in the middle of another character.
				int depth = 0;
				for (size_t pos = rest.size() - close.size() + 1; pos-- > 0;) {
					if (rest.substr(pos).starts_with(close)) ++depth;
					else if (rest.substr(pos).starts_with(open) && --depth == 0) {
						const auto shorter = rtrim(rest.substr(0, pos));
						if (!shorter.empty()) {
							rest = shorter;
							stripped = any = true;
						}
						break;
					}
				}
				break;
			}
		}
		return any ? std::string(rest) : title;
	}

	namespace {
		// Byte length and UTF-16 length of the UTF-8 sequence starting at
		// text[pos]. Invalid bytes count as one byte / one unit each.
		std::pair<size_t, size_t> utf8_char_at(const std::string& text, size_t pos) {
			const auto c = static_cast<unsigned char>(text[pos]);
			size_t bytes = 1, units = 1;
			if      ((c & 0xE0) == 0xC0) bytes = 2;
			else if ((c & 0xF0) == 0xE0) bytes = 3;
			else if ((c & 0xF8) == 0xF0) { bytes = 4; units = 2; } // surrogate pair
			if (pos + bytes > text.size()) bytes = text.size() - pos;
			return {bytes, units};
		}
	}

	std::string fit_discord_text(const std::string& text, size_t maxLen) {
		static const std::string ELLIPSIS = "…";     // 1 UTF-16 unit
		static const std::string PADDING  = "​";     // zero-width space

		size_t units = 0;
		for (size_t pos = 0; pos < text.size();) {
			const auto [b, u] = utf8_char_at(text, pos);
			units += u;
			pos   += b;
		}

		if (units == 0) return text;
		if (units == 1) return text + PADDING;
		if (units <= maxLen) return text;

		// Keep whole characters up to maxLen - 1 units, leaving room for "…"
		size_t pos = 0, kept = 0;
		while (pos < text.size()) {
			const auto [b, u] = utf8_char_at(text, pos);
			if (kept + u > maxLen - 1) break;
			kept += u;
			pos  += b;
		}
		return text.substr(0, pos) + ELLIPSIS;
	}

} // namespace util
