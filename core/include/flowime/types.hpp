#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <optional>

namespace flowime {

enum class InputSchema : uint32_t {
    FullPinyin = 0,
    DoublePinyinXiaohe = 1,
    DoublePinyinZiranma = 2,
    DoublePinyinMicrosoft = 3,
    DoublePinyinSogou = 4,
};

enum FuzzyFlags : uint32_t {
    FUZZY_NONE     = 0,
    FUZZY_ZH_Z     = 1u << 0,
    FUZZY_CH_C     = 1u << 1,
    FUZZY_SH_S     = 1u << 2,
    FUZZY_L_N      = 1u << 3,
    FUZZY_F_H      = 1u << 4,
    FUZZY_R_L      = 1u << 5,
    FUZZY_AN_ANG   = 1u << 6,
    FUZZY_EN_ENG   = 1u << 7,
    FUZZY_IN_ING   = 1u << 8,
    FUZZY_IAN_IANG = 1u << 9,
    FUZZY_UAN_UANG = 1u << 10,
};

enum KeyModifiers : uint32_t {
    MOD_NONE  = 0,
    MOD_SHIFT = 1u << 0,
    MOD_CTRL  = 1u << 1,
    MOD_ALT   = 1u << 2,
    MOD_META  = 1u << 3,
};

enum class KeyCode : uint32_t {
    Unknown = 0,
    Char,
    Backspace,
    Delete,
    Enter,
    Space,
    Escape,
    Tab,
    Left,
    Right,
    Up,
    Down,
    PageUp,
    PageDown,
    Home,
    End,
    ShiftToggle,
    UndoCommit,
    ToggleExpandGrid,
    CaretLeft,
    CaretRight,
    SegmentLeft,
    SegmentRight,
    TogglePunctuation,
    ToggleTraditional,
};

enum class ContextDomain : uint32_t {
    General = 0,
    Medical = 1,
    Coding = 2,
    Law = 3,
    Finance = 4,
    Science = 5,
};

enum class CandidateSource : uint32_t {
    SystemDict = 0,
    UserPack = 1,
    UserLearned = 2,
    Sentence = 3,
    English = 4,
    Snippet = 5,
    Emoji = 6,
    ExtensionV = 7,
    ExtensionU = 8,
    Raw = 9,
    Clipboard = 10,
    Prediction = 11,
};

struct LockedSpan {
    size_t start = 0;
    size_t end = 0;
    std::string word;
    std::string pinyin_key;
};

struct KeyEvent {
    KeyCode code = KeyCode::Unknown;
    uint32_t modifiers = MOD_NONE;
    std::string text; // UTF-8 character if KeyCode::Char
};

struct EngineConfig {
    InputSchema schema = InputSchema::FullPinyin;
    uint32_t fuzzy_flags = FUZZY_NONE;
    uint32_t page_size = 5;
    bool chinese_mode = true;
    bool auto_space = true;         // Smart CJK-ASCII auto-spacing (both cross-commit & intra-sentence)
    bool smart_punctuation = true;  // Context-aware CN/EN punctuation
    bool auto_pair_quotes = true;   // Smart alternating Chinese quotes
    bool english_mixed = false;       // Sentence-level & word-level CN-EN mixed input (default OFF for pure CN)
    bool emoji_suggestions = false;   // Emoji semantic recall (default OFF)
    bool typo_correction = true;      // Key order & QWERTY neighbor typo tolerance
    bool bracket_select = true;       // '[' and ']' 以词定字
    uint32_t shift_mode = 0;          // 0=Both Shifts, 1=Left Shift only, 2=Right Shift only, 3=Disabled
    bool clipboard_enabled = false;   // Conservative default: OFF until opted in
    bool reranker_enabled = true;     // Pluggable on-device long-sentence reranker
    bool next_word_prediction = false;// v3.0: Next-word prediction after commit (default OFF)
    bool esc_auto_english = true;     // v3.0: Auto-switch to English on Esc in Vim/Terminals
    bool aux_code_enabled = true;     // v3.0: Semicolon radical auxiliary code filter (e.g. li;m -> 李)
    bool comma_period_paging = true;  // v0.5: Use ',' and '.' to page candidates while composing
    bool chinese_punctuation = true;  // v0.5: Full-width CN punctuation (Ctrl+. toggles CN/EN)
    bool traditional_chinese = false; // v0.5: Simplified -> Traditional output conversion
    std::string sync_dir;             // v0.16: CRDT sync folder (e.g. iCloud Drive / OneDrive)
    bool auto_sync_enabled = false;   // v0.16: Background silent CRDT sync
    uint32_t auto_sync_interval_minutes = 5; // v0.16: Silent sync check interval (1..1440 min)
    bool context_adaptive_packs = true;      // v0.20: App/context-adaptive vertical pack weighting
};

struct CandidateItem {
    std::string text;               // Displayed candidate text
    std::string commit_text;        // Actual text to commit (usually same as text)
    std::string comment;            // Optional annotation (e.g., pinyin for u-mode, hint)
    std::string pinyin_key;         // Associated normalized pinyin for learning
    double score = 0.0;
    size_t consumed_chars = 0;      // How many raw input characters this candidate consumes
    CandidateSource source = CandidateSource::SystemDict;
    bool typo_corrected = false;    // True when recovered via typo/missing-key correction
};

struct PreeditState {
    std::string display_text;       // Segmented preedit (e.g. "wei'xin" or "微信 shu'ru")
    std::string raw_text;           // Raw typed ASCII buffer
    size_t caret_pos = 0;           // Byte offset in display_text
};

struct CandidatePage {
    std::vector<CandidateItem> items;
    size_t highlighted_index = 0;
    size_t page_index = 0;
    size_t total_candidates = 0;
    bool has_prev_page = false;
    bool has_next_page = false;
    bool expanded_grid = false;     // True when 5x5 multi-row candidate grid is active
};

struct EngineResponse {
    bool consumed = false;
    bool composing = false;
    bool prediction_mode = false;          // True when showing post-commit next-word predictions (no markedText)
    bool chinese_mode = true;
    std::optional<std::string> commit_text;
    uint32_t delete_backward = 0;
    std::optional<PreeditState> preedit;
    std::optional<CandidatePage> candidates;
    std::optional<std::string> mode_badge; // e.g., "中" or "EN"
    std::optional<std::string> aux_hint;   // e.g., "计算器模式" or "剪贴板历史"
};

struct PackInfo {
    std::string id;
    std::string name;
    std::string path;
    uint64_t entry_count = 0;
    bool enabled = true;
    bool is_system = false;
    std::string domain_tag = "general";
};

struct ImportResult {
    bool success = false;
    uint64_t imported_count = 0;
    uint64_t auto_annotated_count = 0;
    uint64_t skipped_count = 0;
    std::string output_path;
    std::string error_message;
};

struct SnippetItem {
    std::string code;
    std::string expansion;
    bool is_dynamic = false;
    int32_t priority = 100;
};

struct BlockedWordEntry {
    std::string pinyin;
    std::string word;
};

struct SyncReport {
    bool success = false;
    uint64_t exported_ops = 0;
    uint64_t imported_ops = 0;
    std::string sync_file_path;
    std::string message;
    bool skipped = false;
};

struct TypingStats {
    uint64_t total_chars = 0;
    uint64_t today_chars = 0;
    uint64_t total_commits = 0;
    uint64_t auto_phrases = 0;
    uint64_t typo_rescues = 0;
    std::string today_date;
};

} // namespace flowime
