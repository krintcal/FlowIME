#pragma once

#include <string>
#include <string_view>

namespace flowime {

// Lightweight zero-dependency Simplified -> Traditional Chinese converter
// (phrase-level disambiguation + high-frequency character table).
class S2TConverter {
public:
    static std::string to_traditional(std::string_view utf8_simplified);
};

} // namespace flowime
