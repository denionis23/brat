#ifndef BRAT_ASCII_H
#define BRAT_ASCII_H

#include <string>
#include <string_view>

inline std::string ascii_lower(std::string_view s) {
    std::string out(s);
    for (char &ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    }
    return out;
}

#endif
