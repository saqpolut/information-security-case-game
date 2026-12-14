#ifndef UI_OPTIONSHUFFLE_H
#define UI_OPTIONSHUFFLE_H

#include <QtGlobal>

#include <array>
#include <cstddef>
#include <functional>
#include <utility>

namespace game{

inline std::array<quint8, 3> shuffledOptionOrder(const std::function<int(int)> &pickIndex){
    std::array<quint8, 3> order{0, 1, 2};
    if (!pickIndex) {
        return order;
    }
    for (int index = 2; index > 0; --index) {
        const int picked = pickIndex(index + 1);
        if (picked < 0 || picked > index) {
            continue;
        }
        std::swap(order[static_cast<std::size_t>(index)],
                  order[static_cast<std::size_t>(picked)]);
    }
    return order;
}

inline std::array<std::array<quint8, 3>, 3> buildCaseDisplayOrder( const std::function<int(int)> &pickIndex){
    return {shuffledOptionOrder(pickIndex),
            shuffledOptionOrder(pickIndex),
            shuffledOptionOrder(pickIndex)};
}

} // namespace game

#endif // UI_OPTIONSHUFFLE_H