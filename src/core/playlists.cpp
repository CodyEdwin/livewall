#include "playlists.h"

#include <algorithm>

namespace lw::playlist {

std::vector<std::string> existing_items(const Playlist& playlist, const std::set<std::string>& available) {
    std::vector<std::string> out;
    for (const auto& id : playlist.items) {
        if (available.count(id) && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    }
    return out;
}

std::string pick_next(const Playlist& playlist, const std::string& current,
                      const std::set<std::string>& available, int direction, std::mt19937_64* rng) {
    std::vector<std::string> items = existing_items(playlist, available);
    if (items.empty()) return "";
    if (playlist.shuffle && direction >= 0) {
        if (items.size() == 1) return items[0];
        std::vector<std::string> candidates;
        for (const auto& id : items)
            if (id != current) candidates.push_back(id);
        if (candidates.empty()) return items[0];
        std::mt19937_64 local;
        if (!rng) {
            std::random_device rd;
            local.seed((static_cast<uint64_t>(rd()) << 32) ^ rd());
            rng = &local;
        }
        std::uniform_int_distribution<std::size_t> dist(0, candidates.size() - 1);
        return candidates[dist(*rng)];
    }
    auto it = std::find(items.begin(), items.end(), current);
    if (it == items.end()) return direction >= 0 ? items.front() : items.back();
    long idx = static_cast<long>(it - items.begin());
    long n = static_cast<long>(items.size());
    long next = ((idx + (direction >= 0 ? 1 : -1)) % n + n) % n;
    return items[static_cast<std::size_t>(next)];
}

} // namespace lw::playlist
