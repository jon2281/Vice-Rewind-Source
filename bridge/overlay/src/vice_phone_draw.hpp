#pragma once

#include <vise.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <memory>
#include <array>
#include <cstdint>
#include <cstdio>
#include "cover_art.hpp"

namespace vicephone {

enum class Row { spotify, youtube, transport, previous, next, shuffle, repeat, theme, saved, exportPage, count };
struct SavedRow { bool youtube=false; std::string title,artist; };
inline constexpr int stripWidth=820,stripHeight=76;
struct View {
    std::string title, artist, player, mode, note;
    bool playing = false, youtube = false, xbox = true;
    bool sunset=false, likeAvailable=false, liked=false, liking=false;
    bool menu=false, repeat=false;
    Row row=Row::transport;
    bool searching=false,canReplay=false;
    std::string query;
    unsigned cursor=0;
    bool library=false,confirmRemove=false,libraryReady=false;
    size_t index=0,total=0,revision=0;
    unsigned playlist=0,mix=1;
    std::array<bool,4> members{};
    static constexpr size_t perPage=5;
    std::array<SavedRow,perPage> saved{};
    int shuffle=-1, players=-1;
    float progress = 0;
    double elapsed=0,duration=0;
    std::shared_ptr<const fm::CoverImage> cover;
    bool homeStrip=false;
};

} // namespace vicephone
