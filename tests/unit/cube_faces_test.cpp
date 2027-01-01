#include "scene/cube_faces.h"
#include <array>
#include <cstdio>

using namespace spin;

int main() {
    int first{}, second{};
    std::array<int,cubeFaceCount-2> copies{};
    for (std::size_t allowed=0;allowed<=copies.size();++allowed) {
        std::vector<int*> cards{&first,&second}, sources, removed;
        const bool success=completeCubeFaces(cards,[&](int* original) -> int* {
            sources.push_back(original);
            const auto next=sources.size()-1;
            return next<allowed ? &copies[next] : nullptr;
        },[&](int* created){ removed.push_back(created); });
        const bool full=allowed==copies.size();
        if (success!=full || cards.size()!=(full?cubeFaceCount:2) ||
            cards[0]!=&first || cards[1]!=&second ||
            sources.size()!=allowed+!full || removed.size()!=(full?0:allowed)) return 1;
        for (std::size_t i=0;i<sources.size();++i)
            if (sources[i]!=(i%2?&second:&first)) return 1;
        for (std::size_t i=0;i<removed.size();++i)
            if (removed[i]!=&copies[allowed-1-i]) return 1;
        if (full) for (std::size_t i=0;i<copies.size();++i)
            if (cards[i+2]!=&copies[i]) return 1;
    }
    std::puts("Cube preparation builds from the original views and rolls back only new faces.");
}
