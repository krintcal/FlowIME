#include "flowime/context_router.hpp"
#include <algorithm>
#include <array>
#include <cctype>

namespace flowime {

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool contains_any(std::string_view haystack, std::initializer_list<const char*> needles) {
    for (const char* n : needles) {
        if (haystack.find(n) != std::string_view::npos) return true;
    }
    return false;
}

int count_hits(std::string_view haystack, std::initializer_list<const char*> needles) {
    int hits = 0;
    for (const char* n : needles) {
        if (haystack.find(n) != std::string_view::npos) ++hits;
    }
    return hits;
}

bool is_coding_app(std::string_view app_id_lower) {
    if (app_id_lower.empty()) return false;
    return contains_any(app_id_lower, {
        "vscode", "code.exe", "cursor", "xcode", "jetbrains", "intellij", "pycharm",
        "clion", "goland", "webstorm", "android studio", "studio64", "devenv",
        "terminal", "iterm", "warp", "kitty", "alacritty", "ghostty", "wezterm",
        "vim", "neovide", "emacs", "sublime", "zed", "windsurf", "antigravity",
        "windowsterminal", "powershell", "cmd.exe", "wt.exe"
    });
}

bool is_medical_app(std::string_view app_id_lower) {
    if (app_id_lower.empty()) return false;
    return contains_any(app_id_lower, {
        "anki", "emr", "his.", "pacs", "dxy", "medlive", "uptodate", "pubmed", "clinical"
    });
}

bool is_science_app(std::string_view app_id_lower) {
    if (app_id_lower.empty()) return false;
    return contains_any(app_id_lower, {
        "zotero", "mendeley", "endnote", "texstudio", "jabref", "cajviewer", "lyx"
    });
}

} // namespace

std::string ContextDomainRouter::domain_to_tag(ContextDomain domain) {
    switch (domain) {
        case ContextDomain::Medical: return "medical";
        case ContextDomain::Coding:  return "coding";
        case ContextDomain::Law:     return "law";
        case ContextDomain::Finance: return "finance";
        case ContextDomain::Science: return "science";
        default:                     return "general";
    }
}

std::string ContextDomainRouter::domain_display_name(ContextDomain domain) {
    switch (domain) {
        case ContextDomain::Medical: return "医学语境";
        case ContextDomain::Coding:  return "编程语境";
        case ContextDomain::Law:     return "法律语境";
        case ContextDomain::Finance: return "财经语境";
        case ContextDomain::Science: return "科研语境";
        default:                     return "通用语境";
    }
}

std::string ContextDomainRouter::infer_pack_domain(std::string_view pack_name, std::string_view file_path) {
    const std::string combined = to_lower_ascii(pack_name) + " " + to_lower_ascii(file_path);
    if (contains_any(combined, {"医学", "临床", "药品", "原研药", "病历", "解剖", "药理", "medical", "med_", "drug"})) {
        return "medical";
    }
    if (contains_any(combined, {"计算机", "编程", "开发", "算法", "软件", "技术", "thuocl_it", "coding", "tech", "dev"})) {
        return "coding";
    }
    if (contains_any(combined, {"法律", "法学", "司法", "合规", "thuocl_law", "law", "legal"})) {
        return "law";
    }
    if (contains_any(combined, {"财经", "金融", "证券", "财税", "会计", "caijing", "finance"})) {
        return "finance";
    }
    if (contains_any(combined, {"科研", "学术", "论文", "实验", "统计", "science", "academic", "research"})) {
        return "science";
    }
    return "general";
}

ContextDecision ContextDomainRouter::evaluate(std::string_view app_bundle_id, std::string_view recent_text) {
    const std::string app_lower = to_lower_ascii(app_bundle_id);

    // Inspect up to the last 160 bytes of recent document / sentence text
    std::string_view tail = recent_text;
    if (tail.size() > 160) {
        size_t pos = tail.size() - 160;
        while (pos < tail.size() && (static_cast<unsigned char>(tail[pos]) & 0xC0) == 0x80) ++pos;
        tail = tail.substr(pos);
    }
    const std::string tail_lower = to_lower_ascii(tail);

    // 1. Score document / recent text keywords
    int scores[6] = {0, 0, 0, 0, 0, 0};

    scores[static_cast<size_t>(ContextDomain::Medical)] += 2 * count_hits(tail, {
        "患者", "诊断", "症状", "体征", "病史", "主诉", "查体", "治疗", "分期", "鉴别",
        "入院", "病历", "手术", "口服", "静滴", "休克", "栓塞", "衰竭", "梗死", "感染",
        "炎症", "宫颈", "心电图", "超声", "穿刺", "活检", "肿瘤", "血压", "心率", "呼吸",
        "眼压", "囊膜", "肺病", "泡沫痰", "抗生素", "受体", "综合征", "病理", "临床", "剂量"
    });
    scores[static_cast<size_t>(ContextDomain::Coding)] += 2 * count_hits(tail_lower, {
        "代码", "函数", "变量", "接口", "编译", "报错", "调试", "数据库", "前端", "后端",
        "算法", "线程", "内存", "仓库", "分支", "提交", "部署", "容器", "模型", "脚本",
        "struct ", "class ", "func ", "const ", "import ", "return ", "select ", "git ",
        "cmake", "python", "swift", "cpp", "json", "http", "api", "sql", "docker"
    });
    scores[static_cast<size_t>(ContextDomain::Law)] += 2 * count_hits(tail, {
        "原告", "被告", "法条", "合同", "违约", "仲裁", "诉讼", "管辖", "判决", "裁定",
        "侵权", "赔偿", "条款", "法定", "合规", "证据", "辩护", "起诉", "公证", "法规"
    });
    scores[static_cast<size_t>(ContextDomain::Finance)] += 2 * count_hits(tail, {
        "财报", "估值", "利率", "通胀", "市值", "营收", "净利", "基金", "债券", "股票",
        "汇率", "央行", "降息", "资产", "负债", "现金流", "分红", "财税", "并购", "风控"
    });
    scores[static_cast<size_t>(ContextDomain::Science)] += 2 * count_hits(tail, {
        "实验", "对照组", "显著性", "文献", "综述", "假设", "样本量", "回归", "方差",
        "置信区间", "盲法", "队列", "随机对照", "指标", "相关性", "论文", "摘要", "引言", "结论"
    });

    // 2. App-level prior (weaker than explicit text anchors so writing medical notes in VSCode still adapts!)
    if (is_coding_app(app_lower)) {
        scores[static_cast<size_t>(ContextDomain::Coding)] += 3;
    } else if (is_medical_app(app_lower)) {
        scores[static_cast<size_t>(ContextDomain::Medical)] += 3;
    } else if (is_science_app(app_lower)) {
        scores[static_cast<size_t>(ContextDomain::Science)] += 3;
    }

    ContextDomain best = ContextDomain::General;
    int best_score = 0;
    for (int d = 1; d <= 5; ++d) {
        if (scores[d] > best_score) {
            best_score = scores[d];
            best = static_cast<ContextDomain>(d);
        }
    }

    ContextDecision out;
    if (best_score < 2) {
        return out;
    }

    out.domain = best;
    out.domain_tag = domain_to_tag(best);
    switch (best) {
        case ContextDomain::Medical:
            out.pack_boost = 1.8;
            out.label = "医学语境 · 已强化医学与药品词包";
            break;
        case ContextDomain::Coding:
            out.pack_boost = 1.6;
            out.boost_english_mixed = true;
            out.label = "编程语境 · 已强化中英混输与开发词";
            break;
        case ContextDomain::Law:
            out.pack_boost = 1.6;
            out.label = "法律语境 · 已强化法律专业词包";
            break;
        case ContextDomain::Finance:
            out.pack_boost = 1.6;
            out.label = "财经语境 · 已强化财经金融词包";
            break;
        case ContextDomain::Science:
            out.pack_boost = 1.6;
            out.label = "科研语境 · 已强化科研与学术词包";
            break;
        default:
            break;
    }
    return out;
}

} // namespace flowime
