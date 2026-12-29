// Pure playlist rotation helpers (no GTK / timers), unit tested directly.
#pragma once

#include "models.h"

#include <random>
#include <set>
#include <string>
#include <vector>

namespace lw::playlist {

// Items of the playlist that exist in `available`, in order, without duplicates.
std::vector<std::string> existing_items(const Playlist& playlist, const std::set<std::string>& available);

// Next item to play. direction >= 0 means forward, < 0 means previous.
// Shuffle (direction >= 0) picks a random item that is not the current one.
// Returns "" when no playable items exist.
std::string pick_next(const Playlist& playlist, const std::string& current,
                      const std::set<std::string>& available, int direction = 1,
                      std::mt19937_64* rng = nullptr);

} // namespace lw::playlist
