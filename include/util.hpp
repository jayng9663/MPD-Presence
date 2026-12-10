#pragma once
#include <string>
#include <vector>

namespace util {

	// Split a string on a delimiter and trim leading/trailing spaces and tabs
	// from each resulting item. Empty items (e.g. from consecutive delimiters
	// or leading/trailing delimiters) are dropped.
	//
	// Shared by main.cpp for both the MPD ignore-list and album-art method
	// order parsing, which previously duplicated this logic inline.
	std::vector<std::string> split_trim(const std::string& input, char delim);

	// Join items with a separator ("a", "b" + ", " -> "a, b").
	std::string join(const std::vector<std::string>& items, const std::string& sep);

	// Year part of a date tag ("2008-08-14" -> "2008"). Returns the input
	// unchanged if it doesn't start with four digits.
	std::string year_from_date(const std::string& date);

	// Whether 'path' is the folder 'dir' or inside it, comparing whole path
	// parts: "Music/ASMR/a.flac" is in "Music/ASMR", "Music/ASMR Collection/
	// a.flac" is not. A trailing '/' on 'dir' is ignored.
	bool path_in_folder(const std::string& path, const std::string& dir);

	// Backslash-escape Lucene query syntax characters (+ - & | ! ( ) { } [ ]
	// ^ " ~ * ? : \ /) so text from tags is searched for literally, e.g.
	// inside release:"..." in a MusicBrainz search.
	std::string lucene_escape(const std::string& text);

	// Remove bracketed text at the end of a title, with the spaces before
	// it: "Title (TV anime OP) [Remastered]" -> "Title". Handles (), [],
	// full-width （） and 【】, including nested pairs. Returns the input
	// unchanged if nothing would be left.
	std::string strip_bracket_suffix(const std::string& title);

	// Reduce a title or artist name to what matters for "is this the same
	// name": ASCII letters lowercased, full-width ASCII turned into normal
	// ASCII ("ＡＢＣ" -> "abc"), and spaces and punctuation (ASCII, curly
	// quotes, dashes, CJK brackets and marks such as 「」・、) removed.
	// Other letters and digits, e.g. Japanese, are kept as they are.
	std::string normalize_name(const std::string& text);

	// Make UTF-8 text fit a Discord activity field, which Discord rejects
	// (dropping the whole update) unless it is 2..maxLen characters long.
	// Length is counted in UTF-16 units, as Discord does, so emoji count as 2.
	// Too long -> cut at a character boundary and end with "…".
	// One character -> padded with a zero-width space. Empty stays empty
	// (the field is then left out of the activity).
	std::string fit_discord_text(const std::string& text, size_t maxLen);

} // namespace util
