# Converts INPUT_HTML into a C++20 header defining get_embedded_settings_html() (UTF-8)
# Uses a hex byte array to avoid MSVC's 16KB string literal limit (C2026).

file(READ "${INPUT_HTML}" _hex HEX)
string(LENGTH "${_hex}" _hex_len)
math(EXPR _byte_count "${_hex_len} / 2")

string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n    " _formatted "${_bytes}")

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_HPP}"
"#pragma once\n#include <cstddef>\n#include <string_view>\n\n"
"namespace flowwin {\n\n"
"inline constexpr unsigned char kFlowSettingsHtmlBytes[] = {\n"
"    ${_formatted}0x00\n"
"};\n\n"
"inline std::string_view get_embedded_settings_html() {\n"
"    return std::string_view(reinterpret_cast<const char*>(kFlowSettingsHtmlBytes), ${_byte_count});\n"
"}\n\n"
"} // namespace flowwin\n"
)
