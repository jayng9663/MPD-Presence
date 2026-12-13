#include "doctest.h"
#include "album_art.hpp"

TEST_CASE("get_album_art_url: builds Cover Art Archive front-500 URL") {
	auto url = get_album_art_url("fb267625-79d7-481a-ac6b-fcc9a10dd397");
	CHECK(url == "https://coverartarchive.org/release/fb267625-79d7-481a-ac6b-fcc9a10dd397/front-500");
}

TEST_CASE("get_release_page_url: builds MusicBrainz release page URL") {
	auto url = get_release_page_url("fb267625-79d7-481a-ac6b-fcc9a10dd397");
	CHECK(url == "https://musicbrainz.org/release/fb267625-79d7-481a-ac6b-fcc9a10dd397");
}

TEST_CASE("get_release_group_art_url: builds Cover Art Archive release-group URL") {
	auto url = get_release_group_art_url("c9fdb94c-4975-4ed6-a96f-ef6d80bb7738");
	CHECK(url == "https://coverartarchive.org/release-group/c9fdb94c-4975-4ed6-a96f-ef6d80bb7738/front-500");
}

TEST_CASE("get_release_group_page_url: builds MusicBrainz release-group page URL") {
	auto url = get_release_group_page_url("c9fdb94c-4975-4ed6-a96f-ef6d80bb7738");
	CHECK(url == "https://musicbrainz.org/release-group/c9fdb94c-4975-4ed6-a96f-ef6d80bb7738");
}

TEST_CASE("build_search_query: artist and album required, date only preferred") {
	CHECK(build_search_query("亜咲花", "I believe what you said", "2020-10-14")
		== R"(+artist:"亜咲花" +release:"I believe what you said" date:2020\-10\-14)");
}

TEST_CASE("build_search_query: no date term when the tag has none") {
	CHECK(build_search_query("Artist", "Album", "")
		== R"(+artist:"Artist" +release:"Album")");
}

TEST_CASE("build_search_query: escapes quotes so they can't end the phrase") {
	CHECK(build_search_query("David Bowie", R"("Heroes")", "1977")
		== R"(+artist:"David Bowie" +release:"\"Heroes\"" date:1977)");
}
