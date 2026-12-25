#pragma once

// std::sort as the exes have it. Items that count as equal come out in an order that depends on the algorithm, and the
// lists of a menu page often hold such items, so the port sorts with the same steps: up to 32 values by insertion, more
// by partition around a guessed middle, and as a heap when that goes too deep. Written after Kanon.exe 0x14023ff00 with
// 0x140241090 (insertion), 0x1402414c0 (partition), 0x140247290 (the middle), 0x1402412e0 and 0x140243130 (heap).

#include <cstddef>
#include <utility>

namespace nyan::luca {

namespace exe_sort {

template <class T, class Less>
void insertion(T* first, T* last, Less less) {
    if (first == last) return;
    for (T* next = first + 1; next != last; ++next) {
        T value = std::move(*next);
        T* hole = next;
        if (less(value, *first)) {
            for (; hole != first; --hole) *hole = std::move(hole[-1]);
        } else {
            for (; less(value, hole[-1]); --hole) *hole = std::move(hole[-1]);
        }
        *hole = std::move(value);
    }
}

template <class T, class Less>
void middleOfThree(T* a, T* b, T* c, Less less) {
    if (less(*b, *a)) std::swap(*b, *a);
    if (less(*c, *b)) {
        std::swap(*c, *b);
        if (less(*b, *a)) std::swap(*b, *a);
    }
}

// The values equal to the pivot stand between the two results.
template <class T, class Less>
std::pair<T*, T*> partition(T* first, T* last, Less less) {
    T* middle = first + ((last - first) >> 1);
    T* const end = last - 1;
    if (const std::ptrdiff_t count = end - first; count > 40) {
        const std::ptrdiff_t step = (count + 1) >> 3;
        middleOfThree(first, first + step, first + 2 * step, less);
        middleOfThree(middle - step, middle, middle + step, less);
        middleOfThree(end - 2 * step, end - step, end, less);
        middleOfThree(first + step, middle, end - step, less);
    } else {
        middleOfThree(first, middle, end, less);
    }

    T* low = middle;  // [low, high) equals the pivot
    T* high = low + 1;
    while (first < low && !less(low[-1], *low) && !less(*low, low[-1])) --low;
    while (high < last && !less(*high, *low) && !less(*low, *high)) ++high;
    T* right = high;
    T* left = low;
    for (;;) {
        for (; right < last; ++right) {
            if (less(*low, *right)) continue;
            if (less(*right, *low)) break;
            if (high != right) std::swap(*high, *right);
            ++high;
        }
        for (; first < left; --left) {
            if (less(left[-1], *low)) continue;
            if (less(*low, left[-1])) break;
            if (--low != left - 1) std::swap(*low, left[-1]);
        }
        if (left == first && right == last) return {low, high};
        if (left == first) {
            if (high != right) std::swap(*low, *high);
            ++high;
            std::swap(*low, *right);
            ++low, ++right;
        } else if (right == last) {
            if (--left != --low) std::swap(*left, *low);
            std::swap(*low, *--high);
        } else {
            std::swap(*right, *--left);
            ++right;
        }
    }
}

// Puts a value into the heap [first, first + count) whose place `hole` is free.
template <class T, class Less>
void sink(T* first, std::ptrdiff_t hole, std::ptrdiff_t count, T value, Less less) {
    const std::ptrdiff_t top = hole;
    const std::ptrdiff_t lastWithTwo = (count - 1) >> 1;
    std::ptrdiff_t at = hole;
    while (at < lastWithTwo) {
        at = 2 * at + 2;
        if (less(first[at], first[at - 1])) --at;
        first[hole] = std::move(first[at]);
        hole = at;
    }
    if (at == lastWithTwo && count % 2 == 0) {
        first[hole] = std::move(first[count - 1]);
        hole = count - 1;
    }
    for (at = (hole - 1) >> 1; top < hole && less(first[at], value); at = (hole - 1) >> 1) {
        first[hole] = std::move(first[at]);
        hole = at;
    }
    first[hole] = std::move(value);
}

template <class T, class Less>
void heap(T* first, T* last, Less less) {
    const std::ptrdiff_t count = last - first;
    for (std::ptrdiff_t hole = count >> 1; hole > 0;) {
        --hole;
        sink(first, hole, count, T(std::move(first[hole])), less);
    }
    for (; last - first >= 2; --last) {
        T value = std::move(last[-1]);
        last[-1] = std::move(*first);
        sink(first, 0, last - 1 - first, std::move(value), less);
    }
}

template <class T, class Less>
void sort(T* first, T* last, std::ptrdiff_t ideal, Less less) {
    for (;;) {
        if (last - first <= 32) return insertion(first, last, less);
        if (ideal <= 0) return heap(first, last, less);
        const auto [low, high] = partition(first, last, less);
        ideal = (ideal >> 1) + (ideal >> 2);
        if (low - first < last - high) {
            sort(first, low, ideal, less);
            first = high;
        } else {
            sort(high, last, ideal, less);
            last = low;
        }
    }
}

}  // namespace exe_sort

// `less` as for std::sort; the list needs data() and size().
template <class List, class Less>
void exeSort(List& list, Less less) {
    exe_sort::sort(list.data(), list.data() + list.size(), static_cast<std::ptrdiff_t>(list.size()), less);
}

}  // namespace nyan::luca
