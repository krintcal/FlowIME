#pragma once

#include "flowime/types.hpp"
#include <string>
#include <string_view>

namespace flowime {

struct ContextDecision {
    ContextDomain domain = ContextDomain::General;
    std::string domain_tag = "general";
    std::string label = "通用语境";
    double pack_boost = 0.0;
    bool boost_english_mixed = false;
};

class ContextDomainRouter {
public:
    static std::string domain_to_tag(ContextDomain domain);
    static std::string domain_display_name(ContextDomain domain);
    static std::string infer_pack_domain(std::string_view pack_name, std::string_view file_path = "");

    static ContextDecision evaluate(std::string_view app_bundle_id, std::string_view recent_text);
};

} // namespace flowime
