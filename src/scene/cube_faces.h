#pragma once
#include <cstddef>
#include <vector>

namespace spin {
inline constexpr std::size_t cubeFaceCount=6;

// Repeat the caller's two to six original views in order. A failed
// preparation discards only the views it created.
template<class Card, class Add, class Remove>
bool completeCubeFaces(std::vector<Card*>& cards,Add add,Remove remove) {
    const auto original=cards.size();
    while (cards.size()<cubeFaceCount) {
        auto* extra=add(cards[cards.size()%original]);
        if (!extra) {
            while (cards.size()>original) {
                auto* created=cards.back();
                cards.pop_back();
                remove(created);
            }
            return false;
        }
        cards.push_back(extra);
    }
    return true;
}
} // namespace spin
