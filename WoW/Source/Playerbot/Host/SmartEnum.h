#pragma once
#include <vector>
#include "Define.h"

// The one thing the headers use of it: the schools of magic, one after another.
namespace EnumUtils {
template <class T> std::vector<T> Iterate() {
    std::vector<T> all;
    for (int i = 0; i < 7; i++) {
        all.push_back(T(i));
    }
    return all;
}
}
