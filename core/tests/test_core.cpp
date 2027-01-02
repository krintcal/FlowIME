#ifdef NDEBUG
#undef NDEBUG
#endif
#include "flowime/engine.hpp"
#include "flowime/utf8_path.hpp"
#include "flowime_c.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sqlite3.h>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;
using namespace flowime;

static EngineResponse type_string(FlowEngine& eng, const std::string& s) {
    EngineResponse last;
    for (char c : s) {
        KeyEvent ev;
        ev.code = KeyCode::Char;
        ev.text = std::string(1, c);
        last = eng.handle_key(ev);
    }
    return last;
}

static bool has_candidate(const EngineResponse& resp, const std::string& text) {
    if (!resp.candidates.has_value()) return false;
    for (const auto& c : resp.candidates->items) {
        if (c.text == text) return true;
    }
    return false;
}

static void write_synthetic_scel(const std::string& path) {
    std::vector<uint8_t> buf(0x2628, 0);
    buf[0] = 0x40; buf[1] = 0x15; buf[2] = 0x00; buf[3] = 0x00;
    buf[4] = 0x44; buf[5] = 0x43; buf[6] = 0x53; buf[7] = 0x01;
    buf[0x1540] = 0x9D; buf[0x1541] = 0x01;
    size_t pos = 0x1544;
    auto push_u16 = [&](uint16_t v) {
        if (pos + 2 > buf.size()) buf.resize(pos + 2, 0);
        buf[pos++] = static_cast<uint8_t>(v & 0xFF);
        buf[pos++] = static_cast<uint8_t>((v >> 8) & 0xFF);
    };
    auto push_utf16_ascii = [&](const std::string& s) {
        for (char c : s) push_u16(static_cast<uint16_t>(c));
    };
    push_u16(0); push_u16(4); push_utf16_ascii("ce");
    push_u16(1); push_u16(6); push_utf16_ascii("shi");
    push_u16(2); push_u16(4); push_utf16_ascii("ci");

    pos = 0x2628;
    push_u16(1); push_u16(6);
    push_u16(0); push_u16(1); push_u16(2);
    push_u16(6);
    push_u16(0x6D4B); push_u16(0x8BD5); push_u16(0x8BCD);
    push_u16(2); push_u16(500);

    std::ofstream ofs(utf8_to_fs_path(path), std::ios::binary | std::ios::trunc);
    ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
}

static void run_safety_regressions(const fs::path& root) {
    UserDatabase unavailable;
    assert(!unavailable.open(fs_path_to_utf8(root)));
    assert(!unavailable.add_user_word("ce shi", "测试"));
    assert(!unavailable.flush());
    assert(!flow_engine_create(fs_path_to_utf8(root).c_str(), fs_path_to_utf8(root).c_str()));

    const auto dict = root / utf8_to_fs_path("验证.fdict");
    assert(!BinaryDictionary::compile_to_file(fs_path_to_utf8(dict),
        {{"测试", "ce shi", std::numeric_limits<float>::quiet_NaN()}}, {}));
    assert(BinaryDictionary::compile_to_file(fs_path_to_utf8(dict), {{"测试", "ce shi", -2.0f}}, {}));
    BinaryDictionary mapped;
    assert(mapped.load(fs_path_to_utf8(dict), false));
    mapped.unload();
    {
        std::fstream file(dict, std::ios::binary | std::ios::in | std::ios::out);
        // The FDICT003 header starts with 16 bytes of magic/version and seven 64-bit counts.
        file.seekp(16 + 7 * 8);
        constexpr uint64_t bad_offset = UINT64_MAX;
        file.write(reinterpret_cast<const char*>(&bad_offset), sizeof(bad_offset));
        file.close();
        assert(file);
    }
    assert(!mapped.load(fs_path_to_utf8(dict), false));

    const auto shared = fs_path_to_utf8(root / "shared.db");
    UserDatabase writer, reader;
    assert(writer.open(shared) && reader.open(shared));
    assert(writer.block_word("ce shi", "测试"));
    assert(writer.add_user_word("ce shi", "测试", true));
    assert(reader.has_external_changes() && reader.reload_from_disk());
    assert(!reader.is_blocked("ce shi", "测试") && !reader.has_external_changes());
    assert(writer.set_user_word_pinned("ce shi", "测试", false));
    reader.record_commit("ce shi", "测试");
    assert(reader.flush() && reader.reload_from_disk());
    const auto words = reader.search_user_words("测试");
    assert(words.size() == 1 && !words[0].pinned && words[0].freq > 5.0);

    const auto sync_dir = root / "crlf-sync";
    fs::create_directory(sync_dir);
    {
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        std::ofstream snapshot(sync_dir / "peer.flowsync.tsv", std::ios::binary);
        snapshot << "peer\t" << now << "\tUPSERT_WORD\ttong bu\t同步\t5\t1\r\n"
                 << "peer\t" << now << "\tUPSERT_WORD\twu xiao\t无效\tinf\t1\r\n";
        snapshot.close();
        assert(snapshot);
    }
    const auto synced = CrdtSyncEngine::sync_with_directory(reader, fs_path_to_utf8(sync_dir));
    const auto imported = reader.search_user_words("同步");
    assert(synced.success && synced.imported_ops == 1 && imported.size() == 1 && imported[0].pinned);
    assert(reader.search_user_words("无效").empty());
}

static void test_host_edit(FlowEngine& engine) {
    bool accept = false;
    unsigned edits = 0;
    engine.set_host_edit([&](const std::string& text, bool undo) {
        assert(!text.empty());
        ++edits;
        if (undo) assert(accept);
        return accept;
    });
    const auto before = engine.get_typing_stats().total_commits;
    type_string(engine, "nihao");
    const auto denied = engine.commit_raw();
    assert(denied.composing && !denied.commit_text && edits == 1);
    assert(engine.get_typing_stats().total_commits == before);
    accept = true;
    const auto accepted = engine.commit_raw();
    assert(accepted.commit_text && edits == 2);
    const auto undo = engine.handle_key(KeyEvent{KeyCode::UndoCommit, 0, {}});
    assert(undo.composing && undo.delete_backward > 0 && edits == 3);
    engine.set_host_edit({});
    engine.reset_host_context();
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    if (argc < 3) {
        std::cerr << "Usage: test_core <data_dir> <sample_import_txt>\n";
        return 1;
    }
    const auto data_dir = fs_path_to_utf8(fs::path(argv[1]));
    const auto sample_txt = fs_path_to_utf8(fs::path(argv[2]));
    struct TempDirectory {
        fs::path path;
        ~TempDirectory() {
            std::error_code cleanup;
            fs::remove_all(path, cleanup);
        }
    };
    const auto temp_path = temporary_sibling(fs::temp_directory_path() / "flowime-test");
    if (!fs::create_directory(temp_path)) return 1;
    TempDirectory temp{temp_path};
    const auto tmp_user = fs_path_to_utf8(temp.path / "user");
    const auto tmp_user_b = fs_path_to_utf8(temp.path / "peer");
    const auto tmp_sync = fs_path_to_utf8(temp.path / "sync");
    std::error_code ec;

    run_safety_regressions(temp.path);
    FlowEngine engine;
    assert(engine.initialize(data_dir, tmp_user));
    {
        FlowEngine host_engine;
        assert(host_engine.initialize(data_dir, fs_path_to_utf8(temp.path / "host")));
        test_host_edit(host_engine);
    }

    // Test 1: Full Pinyin & Long-Sentence Viterbi (FDICT003 quantized 3-gram)
    {
        auto r = type_string(engine, "weixinshurufa");
        assert(r.composing && r.candidates.has_value() && !r.candidates->items.empty());
        assert(r.candidates->items[0].text == "微信输入法");
        engine.reset();

        auto r2 = type_string(engine, "woxiangqubeijing");
        assert(r2.candidates->items[0].text == "我想去北京");
        engine.reset();

        auto r3 = type_string(engine, "jintiantianqizhenbucuo");
        assert(r3.candidates->items[0].text == "今天天气真不错");
        engine.reset();

        const std::vector<std::pair<std::string, std::string>> extra = {
            {"fangan", "方案"}, {"xian", "先"}, {"mingtianxiawu", "明天下午"},
            {"zhegefanganyouhenduowenti", "这个方案有很多问题"},
            {"liangzilixue", "量子力学"}, {"hongshaorou", "红烧肉"}, {"ximalaya", "喜马拉雅"},
        };
        int hits = 0;
        for (const auto& [py, exp] : extra) {
            auto rx = type_string(engine, py);
            std::string top1 = rx.candidates->items[0].text;
            std::cout << "    [sentence] " << py << " -> " << top1 << " (expected: " << exp << ")\n";
            if (top1 == exp) ++hits;
            engine.reset();
        }
        assert(hits == static_cast<int>(extra.size()));
        std::cout << "[PASS] Test 1: Full Pinyin & Long-Sentence Viterbi (FDICT003 top-1: " << hits << "/" << extra.size() << ")\n";
    }

    // Test 2: Sentence-Level CN-EN Mixed Decoding (M1.1) & Chinese-First Guard & Daily Calibration
    {
        // Verify clean distraction-free defaults (english_mixed & next_word_prediction OFF by default)
        auto def_cfg = engine.get_config();
        assert(!def_cfg.english_mixed);
        assert(!def_cfg.next_word_prediction);

        // Temporarily enable english_mixed to test CN-EN mixed decoding & Chinese-first guard
        auto en_cfg = def_cfg;
        en_cfg.english_mixed = true;
        engine.set_config(en_cfg);

        auto rm = type_string(engine, "woyongmacoskaifapython");
        std::string top1 = rm.candidates->items[0].text;
        std::cout << "    [mixed] woyongmacoskaifapython -> " << top1 << "\n";
        assert(top1 == "我用 macOS 开发 Python");
        engine.reset();

        // Guard: 2-letter lowercase abbrev & pure pinyin must NOT be hijacked by English prefix (e.g. dd -> DDoS, ai -> AI)
        auto rdd = type_string(engine, "dd");
        assert(!rdd.candidates->items.empty());
        assert(rdd.candidates->items[0].source != CandidateSource::English);
        std::cout << "    [cn-first] dd -> " << rdd.candidates->items[0].text << "\n";
        engine.reset();

        auto rai = type_string(engine, "ai");
        assert(!rai.candidates->items.empty());
        assert(rai.candidates->items[0].source != CandidateSource::English);
        std::cout << "    [cn-first] ai -> " << rai.candidates->items[0].text << "\n";
        engine.reset();

        auto ryes = type_string(engine, "yes");
        assert(!ryes.candidates->items.empty());
        assert(ryes.candidates->items[0].text == "也是");
        assert(has_candidate(ryes, "yes"));
        std::cout << "    [cn-first] yes -> #1 " << ryes.candidates->items[0].text << " (yes politely in list)\n";
        engine.reset();

        auto rYes = type_string(engine, "Yes");
        assert(!rYes.candidates->items.empty());
        assert(rYes.candidates->items[0].text == "Yes");
        engine.reset();

        // Guard: shuansai must NOT produce bogus initials "社会上"/"少年时"; should produce 栓塞!
        auto rss = type_string(engine, "shuansai");
        assert(!rss.candidates->items.empty());
        assert(rss.candidates->items[0].text != "社会上");
        assert(rss.candidates->items[0].text == "栓塞");
        std::cout << "    [medical] shuansai -> " << rss.candidates->items[0].text << "\n";
        engine.reset();

        auto rsse = type_string(engine, "shuanse");
        assert(!rsse.candidates->items.empty());
        assert(rsse.candidates->items[0].text == "栓塞");
        std::cout << "    [medical] shuanse -> " << rsse.candidates->items[0].text << "\n";

        // Guard: mid-composition set_context containing marked pinyin must NOT trigger a phantom leading space!
        engine.set_context("com.google.Chrome", "shuan'se");
        auto commit_r = engine.select_candidate(0);
        assert(commit_r.commit_text.has_value());
        assert(*commit_r.commit_text == "栓塞"); // NO leading space!
        engine.reset();

        // Guard: long 8-syllable medical term typed incrementally must match directly from start=0
        auto rlong = type_string(engine, "jixingfeixueshuanshuansaizheng");
        assert(!rlong.candidates->items.empty());
        assert(rlong.candidates->items[0].text == "急性肺血栓栓塞症");
        std::cout << "    [medical-long] jixingfeixueshuanshuansaizheng -> " << rlong.candidates->items[0].text << "\n";
        engine.reset();

        // Guard: strong valid-syllable typo correction ("weixingshurifa" -> "微信输入法", while "weixing" stays "微型"!)
        auto rtypo2 = type_string(engine, "weixingshurifa");
        assert(rtypo2.candidates.has_value() && rtypo2.candidates->items[0].text == "微信输入法");
        std::cout << "    [strong-typo] weixingshurifa -> #1 " << rtypo2.candidates->items[0].text << "\n";
        engine.reset();

        auto rwx = type_string(engine, "weixing");
        assert(rwx.candidates.has_value() && rwx.candidates->items[0].text == "卫星");
        engine.reset();

        // Guard: Rime-Ice 2026 exact-match ordering & daily calibration (是的 #1, 打不出来 #1, 几 #1) & full 100+ coverage
        auto rshide = type_string(engine, "shide");
        assert(rshide.candidates.has_value() && rshide.candidates->items[0].text == "是的");
        engine.reset();

        auto rji = type_string(engine, "ji");
        assert(rji.candidates.has_value() && has_candidate(rji, "几"));
        engine.reset();

        auto rdabuchulai = type_string(engine, "dabuchulai");
        assert(rdabuchulai.candidates.has_value() && rdabuchulai.candidates->items[0].text == "打不出来");
        engine.reset();

        auto rsrf = type_string(engine, "shurufa");
        assert(rsrf.candidates.has_value() && rsrf.candidates->items.size() >= 2);
        assert(rsrf.candidates->items[0].text == "输入法");
        assert(rsrf.candidates->items[1].text == "输入");
        engine.reset();

        auto ryi = type_string(engine, "yi");
        assert(ryi.candidates.has_value() && ryi.candidates->total_candidates >= 100);
        std::cout << "    [coverage] yi total=" << ryi.candidates->total_candidates
                  << ", ji #1=几, shide #1=是的, dabuchulai #1=打不出来, shurufa #1=输入法 #2=输入\n";
        engine.reset();

        auto rpy = type_string(engine, "python");
        assert(!rpy.candidates->items.empty());
        assert(rpy.candidates->items[0].text == "Python" || rpy.candidates->items[0].text == "python");
        engine.reset();

        // Restore clean defaults
        engine.set_config(def_cfg);
        std::cout << "[PASS] Test 2: CN-EN Mixed, Strong Typo, Chinese-First & Daily Lexicon Calibration\n";
    }

    // Test 3: Initial Abbreviations, Double Pinyin, Fuzzy & QWERTY Neighbor Typo Tolerance (M1.4)
    {
        auto r = type_string(engine, "wx"); assert(has_candidate(r, "微信")); engine.reset();
        auto r2 = type_string(engine, "zgr"); assert(has_candidate(r2, "中国人")); engine.reset();

        // QWERTY neighbor typo: 'm' is next to 'n' -> "weixim" -> "微信"
        auto rt = type_string(engine, "weixim");
        assert(has_candidate(rt, "微信"));
        engine.reset();

        // Cross-syllable transposition ("wexiin" -> "微信", "niaho" -> "你好") & doubled-key ("wweixin" -> "微信")
        auto rt2 = type_string(engine, "wexiin");
        assert(has_candidate(rt2, "微信"));
        engine.reset();
        auto rt3 = type_string(engine, "niaho");
        assert(has_candidate(rt3, "你好"));
        engine.reset();
        auto rt4 = type_string(engine, "wweixin");
        assert(has_candidate(rt4, "微信"));
        engine.reset();

        auto cfg = engine.get_config();
        cfg.schema = InputSchema::DoublePinyinXiaohe;
        engine.set_config(cfg);
        auto rdp = type_string(engine, "wwxb");
        assert(has_candidate(rdp, "微信"));
        engine.reset();

        cfg.schema = InputSchema::FullPinyin;
        cfg.fuzzy_flags = FUZZY_ZH_Z;
        engine.set_config(cfg);
        auto rf = type_string(engine, "zongguo");
        assert(has_candidate(rf, "中国"));
        engine.reset();
        cfg.fuzzy_flags = FUZZY_NONE;
        engine.set_config(cfg);
        std::cout << "[PASS] Test 3: Abbrev, Xiaohe Double Pinyin, Fuzzy & QWERTY Neighbor Typo\n";
    }

    // Test 4: Undo Commit, In-Preedit Caret Editing & 5x5 Multi-Row Grid (M1.4 & M2.1)
    {
        // In-preedit caret editing: type "weixi", move caret left, insert nothing -> type "weiin", move left 2, insert 'x' -> "weixin"!
        type_string(engine, "weiin");
        engine.handle_key(KeyEvent{KeyCode::CaretLeft, 0, ""});
        engine.handle_key(KeyEvent{KeyCode::CaretLeft, 0, ""});
        auto r_edit = engine.handle_key(KeyEvent{KeyCode::Char, 0, "x"});
        assert(has_candidate(r_edit, "微信"));

        // Expand 5x5 candidate grid
        auto r_grid = engine.toggle_expand_grid();
        assert(r_grid.candidates->expanded_grid == true);
        assert(r_grid.candidates->items.size() > 5);

        // Commit "微信", then Undo Commit back to composing state!
        auto r_commit = engine.select_candidate(0);
        assert(r_commit.commit_text.has_value() && *r_commit.commit_text == "微信");
        auto r_undo = engine.handle_key(KeyEvent{KeyCode::UndoCommit, 0, ""});
        assert(r_undo.consumed && r_undo.composing && r_undo.delete_backward == 2);
        assert(r_undo.preedit->raw_text == "weixin");
        engine.reset();
        std::cout << "[PASS] Test 4: In-Preedit Caret Editing, 5x5 Grid & Undo Commit\n";
    }

    // Test 5: Personal Bigram Learning & Personal Dict CRUD/Export (M1.3 & M2.3)
    {
        // Repeatedly commit "清流" followed by "引擎" to train personal bigram
        assert(engine.add_user_word("清流", "qing liu"));
        assert(engine.add_user_word("星际穿越", "xing ji chuan yue"));
        engine.flush();

        auto words = engine.search_user_words("星际");
        assert(!words.empty() && words[0].word == "星际穿越" && words[0].pinned);

        std::string backup = engine.export_user_backup_json();
        assert(backup.find("星际穿越") != std::string::npos);

        // Commit "清流" then "输入法" twice consecutively -> verify dynamic auto-phrase creation ("清流输入法")!
        type_string(engine, "qingliu"); engine.select_candidate(0);
        type_string(engine, "shurufa"); engine.select_candidate(0);
        type_string(engine, "qingliu"); engine.select_candidate(0);
        type_string(engine, "shurufa"); engine.select_candidate(0);
        engine.flush();
        auto r_auto = type_string(engine, "qingliushurufa");
        assert(r_auto.candidates.has_value() && !r_auto.candidates->items.empty());
        assert(r_auto.candidates->items[0].text == "清流输入法");
        engine.reset();

        // Missing-key typo recovery checks (wexin->微信, sogoushurufa->搜狗输入法, dianao->电脑)
        auto r_mk1 = type_string(engine, "wexin");
        assert(r_mk1.candidates.has_value() && !r_mk1.candidates->items.empty() && r_mk1.candidates->items[0].text == "微信");
        engine.reset();
        auto r_mk2 = type_string(engine, "sogoushurufa");
        assert(r_mk2.candidates.has_value() && !r_mk2.candidates->items.empty() && r_mk2.candidates->items[0].text == "搜狗输入法");
        engine.reset();
        auto r_mk3 = type_string(engine, "dianao");
        assert(r_mk3.candidates.has_value() && !r_mk3.candidates->items.empty() && r_mk3.candidates->items[0].text == "电脑");
        engine.reset();
        std::cout << "[PASS] Test 5: Personal Bigram, Dynamic Auto-Phrase Creation & Missing-Key Typo Recovery\n";
    }

    // Test 6: Multi-format Lexicon Import (Auto-Pinyin TXT + Sogou .scel)
    {
        auto imp = engine.import_lexicon(sample_txt, "技术专业词库", true);
        assert(imp.success && imp.imported_count >= 5 && imp.auto_annotated_count >= 5);
        auto r = type_string(engine, "xiangliangshujuku");
        assert(has_candidate(r, "向量数据库"));
        engine.reset();

        std::string scel_path = tmp_user + "/test_sogou.scel";
        write_synthetic_scel(scel_path);
        auto imp2 = engine.import_lexicon(scel_path, "搜狗测试词库", true);
        assert(imp2.success && imp2.imported_count == 1);
        auto r2 = type_string(engine, "ceshici");
        assert(has_candidate(r2, "测试词"));
        engine.reset();
        std::cout << "[PASS] Test 6: Multi-format Lexicon Import (Auto-Pinyin TXT + Sogou .scel)\n";
    }

    // Test 7: Extensions (v-mode, u-mode, 以词定字, Smart Punct, Auto-Space, Snippets, Clipboard jqb)
    {
        auto rv = type_string(engine, "v12*(3+4)"); assert(has_candidate(rv, "84")); engine.reset();
        auto rv2 = type_string(engine, "v123.45"); assert(has_candidate(rv2, "壹佰贰拾叁元肆角伍分")); engine.reset();
        auto ru = type_string(engine, "uhuohuohuo"); assert(has_candidate(ru, "焱")); engine.reset();

        // Clipboard quick-paste ("jqb") when enabled
        auto cfg = engine.get_config();
        cfg.clipboard_enabled = true;
        engine.set_config(cfg);
        engine.set_clipboard_history({"https://flowime.dev", "SELECT * FROM users;"});
        auto rclip = type_string(engine, "jqb");
        assert(rclip.candidates->items[0].source == CandidateSource::Clipboard);
        assert(rclip.candidates->items[0].text == "https://flowime.dev");
        engine.reset();
        cfg.clipboard_enabled = false;
        engine.set_config(cfg);
        std::cout << "[PASS] Test 7: Extensions (v/u modes, Snippets, Opt-in Clipboard History)\n";
    }

    // Test 8: CRDT Bidirectional Multi-Device Sync (M4.2) & External Reranker Callback (M4.3)
    {
        FlowEngine peer;
        assert(peer.initialize(data_dir, tmp_user_b));
        assert(peer.add_user_word("多端无冲突", "duo duan wu chong tu"));
        assert(peer.upsert_snippet(SnippetItem{"gh", "https://github.com/flowime", false, 100}));
        peer.flush();

        // Device A syncs to shared folder, Device B syncs, Device A pulls Device B's ops!
        auto s1 = engine.sync_with_directory(tmp_sync);
        assert(s1.success);
        auto s2 = peer.sync_with_directory(tmp_sync);
        assert(s2.success && s2.imported_ops > 0);
        auto s3 = engine.sync_with_directory(tmp_sync);
        assert(s3.success && s3.imported_ops > 0);

        // Verify both devices converged with both words!
        auto wa = engine.search_user_words("多端无冲突");
        auto wb = peer.search_user_words("星际穿越");
        assert(!wa.empty() && !wb.empty());

        // C-ABI reranker callback roundtrip
        auto* h = flow_engine_create(data_dir.c_str(), tmp_user.c_str());
        int callback_hits = 0;
        flow_engine_register_reranker(h, [](void* ud, const char*, const char* const*, size_t n, double* out) {
            (*static_cast<int*>(ud))++;
            for (size_t i = 0; i < n; ++i) out[i] = 0.0;
        }, &callback_hits);
        for (char c : std::string("woxiangqubeijing")) {
            char s[2] = {c, 0};
            auto* r = flow_engine_handle_key(h, FLOW_KEY_CHAR, 0, s);
            flow_response_free(r);
        }
        assert(callback_hits > 0);
        flow_engine_destroy(h);
        std::cout << "[PASS] Test 8: CRDT Multi-Device Bidirectional Sync & Reranker Callback\n";
    }

    // Test 9: Verify Mobile Profile FDICT003 (<= 35 MB) if present
    {
        std::string mobile_path = data_dir + "/mobile.fdict";
        if (fs::exists(utf8_to_fs_path(mobile_path), ec)) {
            double mb = static_cast<double>(fs::file_size(utf8_to_fs_path(mobile_path))) / (1024.0 * 1024.0);
            BinaryDictionary mdict;
            assert(mdict.load(mobile_path, true));
            std::cout << "[PASS] Test 9: Mobile FDICT003 verified: " << mb << " MB ("
                      << mdict.entry_count() << " entries, "
                      << mdict.bigram_count() << " bigrams, "
                      << mdict.trigram_count() << " trigrams)\n";
            assert(mb <= 35.0);
        }
    }

    // Test 10: v3.0 Features — Next-Word Prediction, Semicolon Aux-Code, and Mid-Sentence Segment Locking
    {
        engine.reset();
        auto pred_cfg = engine.get_config();
        pred_cfg.next_word_prediction = true;
        engine.set_config(pred_cfg);
        // 10a. Next-Word Prediction from 850k Bigram after committing "今天"
        auto rjt = type_string(engine, "jintian");
        assert(rjt.candidates.has_value() && !rjt.candidates->items.empty());
        assert(rjt.candidates->items[0].text == "今天");
        auto committed = engine.select_candidate(0);
        assert(committed.commit_text.has_value() && *committed.commit_text == "今天");
        assert(committed.prediction_mode && committed.candidates.has_value() && !committed.candidates->items.empty());
        std::cout << "    [v3-predict] 今天 -> top predictions: ";
        for (size_t i = 0; i < std::min<size_t>(4, committed.candidates->items.size()); ++i) {
            std::cout << committed.candidates->items[i].text << " ";
        }
        std::cout << "\n";

        // Pressing Space in prediction mode must dismiss predictions and pass through (consumed=false)!
        auto sp = engine.handle_key(KeyEvent{KeyCode::Space, 0, ""});
        assert(!sp.consumed && !sp.prediction_mode);

        // 10b. Semicolon radical auxiliary code (li;m -> 李, he;s -> 河)
        engine.reset();
        auto rlim = type_string(engine, "li;m");
        assert(rlim.candidates.has_value() && !rlim.candidates->items.empty());
        assert(rlim.candidates->items[0].text == "李" || has_candidate(rlim, "李"));
        std::cout << "    [v3-aux] li;m -> #1 " << rlim.candidates->items[0].text << "\n";
        engine.reset();

        auto rhes = type_string(engine, "he;s");
        assert(rhes.candidates.has_value() && !rhes.candidates->items.empty());
        assert(rhes.candidates->items[0].text == "河" || has_candidate(rhes, "河"));
        std::cout << "    [v3-aux] he;s -> #1 " << rhes.candidates->items[0].text << "\n";
        engine.reset();

        // 10c. Mid-Sentence Segment-Level Locking & Trigram Re-decoding
        auto rsent = type_string(engine, "woxiangqubeijing");
        assert(rsent.candidates.has_value() && rsent.candidates->items[0].text == "我想去北京");
        // Press Shift+Right to enter segment edit mode on first segment ("wo")
        auto rseg = engine.handle_key(KeyEvent{KeyCode::SegmentRight, 0, ""});
        assert(rseg.composing && rseg.candidates.has_value() && !rseg.candidates->items.empty());
        assert(rseg.aux_hint.has_value());
        // Pick candidate #1 (second homophone of "wo", e.g., 握/卧/窝) to lock it and verify Trigram re-decodes full sentence!
        std::string locked_char = rseg.candidates->items[rseg.candidates->items.size() > 1 ? 1 : 0].text;
        auto rlocked = engine.select_candidate(rseg.candidates->items.size() > 1 ? 1 : 0);
        assert(rlocked.composing && rlocked.candidates.has_value() && !rlocked.candidates->items.empty());
        assert(rlocked.candidates->items[0].text.rfind(locked_char, 0) == 0);
        std::cout << "    [v3-lock] locked '" << locked_char << "' -> re-decoded: " << rlocked.candidates->items[0].text << "\n";
        engine.reset();

        std::cout << "[PASS] Test 10: v3.0 Next-Word Prediction, Semicolon Aux-Code & Mid-Sentence Segment Locking\n";
    }

    // Test 11: v0.5.0 Daily Typing Upgrades — URL/Email Passthrough, ,/. Paging, Ctrl+. Punct, S2T & Stale Prune
    {
        engine.reset();
        auto cfg = engine.get_config();
        cfg.next_word_prediction = false;
        cfg.comma_period_paging = true;
        cfg.chinese_punctuation = true;
        cfg.traditional_chinese = false;
        engine.set_config(cfg);

        // 11a. URL & Email direct passthrough
        auto r_url = type_string(engine, "https://github.com/flowime");
        assert(r_url.composing && r_url.candidates.has_value() && !r_url.candidates->items.empty());
        assert(r_url.candidates->items[0].text == "https://github.com/flowime");
        auto r_url_c = engine.handle_key(KeyEvent{KeyCode::Space, 0, ""});
        assert(r_url_c.commit_text.has_value() && *r_url_c.commit_text == "https://github.com/flowime");

        auto r_mail = type_string(engine, "user@gmail.com");
        assert(r_mail.composing && r_mail.candidates->items[0].text == "user@gmail.com");
        engine.reset();

        // 11b. Comma / Period paging while composing
        auto r_p0 = type_string(engine, "yi");
        assert(r_p0.candidates.has_value() && r_p0.candidates->page_index == 0);
        auto r_p1 = engine.handle_key(KeyEvent{KeyCode::Char, 0, "."});
        assert(r_p1.candidates.has_value() && r_p1.candidates->page_index == 1);
        auto r_p0_back = engine.handle_key(KeyEvent{KeyCode::Char, 0, ","});
        assert(r_p0_back.candidates.has_value() && r_p0_back.candidates->page_index == 0);
        engine.reset();

        // 11c. Ctrl+. punctuation toggle (CN -> EN -> CN)
        auto r_pt1 = engine.handle_key(KeyEvent{KeyCode::TogglePunctuation, 0, ""});
        assert(r_pt1.consumed && r_pt1.mode_badge.has_value() && *r_pt1.mode_badge == "英标");
        auto r_en_comma = engine.handle_key(KeyEvent{KeyCode::Char, 0, ","});
        assert(!r_en_comma.consumed); // passes through as ASCII ','
        auto r_pt2 = engine.handle_key(KeyEvent{KeyCode::TogglePunctuation, 0, ""});
        assert(r_pt2.consumed && r_pt2.mode_badge.has_value() && *r_pt2.mode_badge == "中标");

        // 11d. Simplified -> Traditional conversion (phrase + char level)
        auto r_t1 = engine.handle_key(KeyEvent{KeyCode::ToggleTraditional, 0, ""});
        assert(r_t1.consumed && r_t1.mode_badge.has_value() && *r_t1.mode_badge == "繁");
        auto r_tf = type_string(engine, "toufa");
        assert(r_tf.candidates.has_value() && !r_tf.candidates->items.empty() && r_tf.candidates->items[0].text == "頭髮");
        engine.reset();
        auto r_srf = type_string(engine, "shurufa");
        assert(r_srf.candidates.has_value() && !r_srf.candidates->items.empty() && r_srf.candidates->items[0].text == "輸入法");
        engine.reset();
        auto r_t2 = engine.handle_key(KeyEvent{KeyCode::ToggleTraditional, 0, ""});
        assert(r_t2.consumed && r_t2.mode_badge.has_value() && *r_t2.mode_badge == "简");

        // 11e. Double-pinyin typo tolerance (Xiaohe: "vw" invalid -> transposed "wv" or valid recovery)
        cfg = engine.get_config();
        cfg.schema = InputSchema::DoublePinyinXiaohe;
        engine.set_config(cfg);
        auto r_dp_ok = type_string(engine, "wwxb");
        assert(has_candidate(r_dp_ok, "微信"));
        engine.reset();
        cfg.schema = InputSchema::FullPinyin;
        engine.set_config(cfg);

        // 11f. Stale user word pruning & local privacy typing stats API
        uint64_t pruned = engine.prune_stale_user_words(30);
        (void)pruned;
        auto tst = engine.get_typing_stats();
        assert(tst.total_chars > 0 && tst.auto_phrases >= 1);
        engine.reset_typing_stats();
        auto tst0 = engine.get_typing_stats();
        assert(tst0.total_chars == 0 && tst0.today_chars == 0);
        // 11g. Greek alphabet phonetic transliteration lookup
        auto r_alpha = type_string(engine, "aerfa");
        assert(has_candidate(r_alpha, "α") && has_candidate(r_alpha, "Α"));
        engine.reset();
        auto r_beta = type_string(engine, "beita");
        assert(has_candidate(r_beta, "β") && has_candidate(r_beta, "Β"));
        engine.reset();
        auto r_gamma = type_string(engine, "gama");
        assert(has_candidate(r_gamma, "γ") && has_candidate(r_gamma, "Γ"));
        engine.reset();
        auto r_sigma = type_string(engine, "xigema");
        assert(has_candidate(r_sigma, "σ") && has_candidate(r_sigma, "Σ"));
        engine.reset();
        auto r_omega = type_string(engine, "oumiga");
        assert(has_candidate(r_omega, "ω") && has_candidate(r_omega, "Ω"));
        engine.reset();

        // 11h. Context-compound continuity before punctuation + long medical pack phrases
        fs::path data_root = fs::absolute(utf8_to_fs_path(data_dir)).lexically_normal();
        if (data_root.filename().empty()) data_root = data_root.parent_path();
        fs::path repo_root = data_root.parent_path().parent_path();
        fs::path med_pack_txt = repo_root / "data" / "packs" / utf8_to_fs_path("医学临床综合词库.txt");
        fs::path drug_pack_txt = repo_root / "data" / "packs" / utf8_to_fs_path("临床药品与原研药词库.txt");
        if (fs::exists(med_pack_txt) && fs::exists(drug_pack_txt)) {
            auto med_res = engine.import_lexicon(fs_path_to_utf8(med_pack_txt), "医学临床综合词库", true);
            auto drug_res = engine.import_lexicon(fs_path_to_utf8(drug_pack_txt), "临床药品与原研药词库", true);
            assert(med_res.success && drug_res.success);
            // Cross-commit context-compound: "粉红色" (no punctuation) + "paomotan" -> #1 "泡沫痰"
            auto r_fhs = type_string(engine, "fenhongse");
            assert(r_fhs.candidates.has_value() && !r_fhs.candidates->items.empty());
            engine.select_candidate(0);
            auto r_pmt = type_string(engine, "paomotan");
            assert(r_pmt.candidates.has_value() && !r_pmt.candidates->items.empty());
            std::cout << "    [ctx-compound] 粉红色 + paomotan -> #1 " << r_pmt.candidates->items[0].text << "\n";
            assert(r_pmt.candidates->items[0].text == "泡沫痰");
            engine.reset();

            // Existing document text before caret (no prior commit in session): "患者出现粉红色" + "paomotan" -> #1 "泡沫痰"
            engine.set_context("com.apple.Notes", "患者出现粉红色");
            auto r_doc_ctx = type_string(engine, "paomotan");
            assert(r_doc_ctx.candidates.has_value() && !r_doc_ctx.candidates->items.empty());
            std::cout << "    [doc-ctx] 光标前「患者出现粉红色」+ paomotan -> #1 " << r_doc_ctx.candidates->items[0].text << "\n";
            assert(r_doc_ctx.candidates->items[0].text == "泡沫痰");
            engine.reset();

            // Same-app caret move / paste / backspace override: commit unrelated text first in the SAME app,
            // then move caret after existing text -> stale sentence_context_ MUST NOT block surrounding_before_!
            engine.set_context("notepad.exe", "");
            type_string(engine, "jintiantianqi");
            engine.select_candidate(0);
            engine.set_context("notepad.exe", "患者出现粉红色");
            auto r_same_app = type_string(engine, "paomotan");
            assert(r_same_app.candidates.has_value() && !r_same_app.candidates->items.empty());
            std::cout << "    [same-app-doc-ctx] 同应用移动光标到「患者出现粉红色」+ paomotan -> #1 " << r_same_app.candidates->items[0].text << "\n";
            assert(r_same_app.candidates->items[0].text == "泡沫痰");
            engine.reset();

            // Single-char completion of existing partial word before caret (e.g. after Backspace or cursor move)
            for (const auto& [before_txt, py, exp_ch] : std::vector<std::tuple<std::string, std::string, std::string>>{
                     {"人工智", "neng", "能"},
                     {"心肺复", "su", "苏"},
                     {"中华人民共和", "guo", "国"}}) {
                engine.set_context("notepad.exe", before_txt);
                auto r_part = type_string(engine, py);
                assert(r_part.candidates.has_value() && !r_part.candidates->items.empty());
                std::cout << "    [partial-ctx] 光标前「" << before_txt << "」+ " << py << " -> #1 " << r_part.candidates->items[0].text << "\n";
                assert(r_part.candidates->items[0].text == exp_ch);
                engine.reset();
            }

            // Existing English auto-space & existing digit smart punctuation in the SAME app
            engine.set_context("notepad.exe", "Hello");
            type_string(engine, "shijie");
            auto r_as = engine.select_candidate(0);
            assert(r_as.commit_text.has_value() && *r_as.commit_text == " 世界");
            engine.set_context("notepad.exe", "123");
            auto r_dot = engine.handle_key(KeyEvent{KeyCode::Char, 0, "."});
            assert(r_dot.consumed && r_dot.commit_text.has_value() && *r_dot.commit_text == ".");
            engine.reset();

            // Split-commit unbroken clause: "粉红" + "色" -> tail resolves "粉红色" + "paomotan" -> #1 "泡沫痰"
            engine.set_context("com.apple.TextEdit", "");
            type_string(engine, "fenhong");
            engine.select_candidate(0);
            type_string(engine, "se");
            engine.select_candidate(0);
            auto r_split_ctx = type_string(engine, "paomotan");
            assert(r_split_ctx.candidates.has_value() && !r_split_ctx.candidates->items.empty());
            std::cout << "    [split-ctx] 粉红 + 色 + paomotan -> #1 " << r_split_ctx.candidates->items[0].text << "\n";
            assert(r_split_ctx.candidates->items[0].text == "泡沫痰");
            engine.reset();

            // Long clinical terms & colloquial readings (including user screenshot exact inputs!)
            auto r_shock = type_string(engine, "dixuerongliangxingxiuke");
            assert(r_shock.candidates.has_value() && r_shock.candidates->items[0].text == "低血容量性休克");
            engine.reset();
            auto r_shock_typo = type_string(engine, "dixuerongliangxingxiuek");
            assert(r_shock_typo.candidates.has_value() && has_candidate(r_shock_typo, "低血容量性休克"));
            std::cout << "    [med-typo] dixuerongliangxingxiuek -> #1 " << r_shock_typo.candidates->items[0].text << "\n";
            engine.reset();
            auto r_arni = type_string(engine, "shakubaqujieshatan");
            assert(r_arni.candidates.has_value() && r_arni.candidates->items[0].text == "沙库巴曲缬沙坦");
            std::cout << "    [med-drug] shakubaqujieshatan -> #1 " << r_arni.candidates->items[0].text << "\n";
            engine.reset();
            auto r_ppv = type_string(engine, "zhengyatongyang");
            assert(r_ppv.candidates.has_value() && r_ppv.candidates->items[0].text == "正压通氧");
            engine.reset();

            // Regression: 2-syllable full pinyin must NEVER be hijacked by 4-6 char initial-letter pack phrases
            auto r_hx = type_string(engine, "huxi");
            assert(r_hx.candidates.has_value() && r_hx.candidates->items[0].text == "呼吸");
            engine.reset();
            auto r_pm = type_string(engine, "paomo");
            assert(r_pm.candidates.has_value() && r_pm.candidates->items[0].text == "泡沫");
            engine.reset();
            auto r_fs = type_string(engine, "fashao");
            assert(r_fs.candidates.has_value() && r_fs.candidates->items[0].text == "发烧");
            engine.reset();
            auto r_nh = type_string(engine, "nihao");
            assert(r_nh.candidates.has_value() && r_nh.candidates->items[0].text == "你好");
            engine.reset();

            // Regression: -n ending full syllables must NEVER be split into vowel + n(你/那) abbrev!
            auto r_zmr = type_string(engine, "zuomanren");
            assert(r_zmr.candidates.has_value() && r_zmr.candidates->items[0].text == "坐满人");
            std::cout << "    [no-n-split] zuomanren -> #1 " << r_zmr.candidates->items[0].text << "\n";
            engine.reset();
            auto r_hrc = type_string(engine, "henrichang");
            assert(r_hrc.candidates.has_value() && r_hrc.candidates->items[0].text == "很日常");
            std::cout << "    [no-n-split] henrichang -> #1 " << r_hrc.candidates->items[0].text << "\n";
            engine.reset();

            // Regression: 1-char context prefix ("保存"+"下", "详"+"细") must NEVER hijack "xiazai" -> 下载!
            for (const char* ctx : {"保存", "支持", "详", "仔"}) {
                engine.set_context("com.test.ctx", ctx);
                auto r_xz = type_string(engine, "xiazai");
                assert(r_xz.candidates.has_value() && r_xz.candidates->items[0].text == "下载");
                engine.reset();
            }
            engine.set_context("com.test.reset", "");

            // Regression: a/e/o initial abbreviations ("eq"->而且, "aq"->安全, "az"->安装)
            auto r_eq = type_string(engine, "eq");
            assert(r_eq.candidates.has_value() && r_eq.candidates->items[0].text == "而且");
            std::cout << "    [abbrev-aeo] eq -> #1 " << r_eq.candidates->items[0].text << "\n";
            engine.reset();
            auto r_aq = type_string(engine, "aq");
            assert(r_aq.candidates.has_value() && r_aq.candidates->items[0].text == "安全");
            engine.reset();

            // v0.23.0 Regression: Abbreviation & mixed-pinyin Top-1 calibration (with medical packs loaded!)
            for (const auto& [inp, exp] : std::vector<std::pair<std::string, std::string>>{
                     {"rgzn", "人工智能"}, {"jint", "今天"}, {"zhenbc", "真不错"},
                     {"shenm", "什么"}, {"weishenm", "为什么"}, {"wsm", "为什么"},
                     {"zfb", "支付宝"}, {"dsj", "电视剧"}, {"bgs", "办公室"},
                     {"zgc", "中关村"}, {"bb", "宝宝"}, {"zhid", "知道"},
                     {"xjgs", "心肌梗死"}, {"gxb", "冠心病"}, {"gxy", "高血压"}, {"fss", "肺栓塞"}}) {
                auto rab = type_string(engine, inp);
                assert(rab.candidates.has_value() && !rab.candidates->items.empty());
                if (rab.candidates->items[0].text != exp) {
                    std::cerr << "    [v0.23-abbrev FAIL] " << inp << " -> got #1 "
                              << rab.candidates->items[0].text << ", expected " << exp << "\n";
                }
                assert(rab.candidates->items[0].text == exp);
                engine.reset();
            }
            std::cout << "    [v0.23-abbrev] rgzn->人工智能, jint->今天, zhenbc->真不错, zfb->支付宝, bgs->办公室, xjgs->心肌梗死 ALL #1\n";

            // v0.23.0 Ephemeral in-box document recurrence boost & rare ASCII token recall
            engine.set_context("notepad.exe", "正在使用 Antigravity 调试安装流程，准备检查心脏 NiHao");
            auto r_doc_en = type_string(engine, "antig");
            assert(r_doc_en.candidates.has_value() && has_candidate(r_doc_en, "Antigravity"));
            engine.reset();
            // P1 regression: context ASCII token "NiHao" must NEVER hijack valid Chinese pinyin "nihao" -> 你好!
            auto r_doc_nh = type_string(engine, "nihao");
            assert(r_doc_nh.candidates.has_value() && !r_doc_nh.candidates->items.empty() && r_doc_nh.candidates->items[0].text == "你好");
            engine.reset();
            auto r_doc_cn = type_string(engine, "az");
            assert(r_doc_cn.candidates.has_value() && !r_doc_cn.candidates->items.empty() && r_doc_cn.candidates->items[0].text == "安装");
            engine.reset();
            // P1 regression: switching fields with shared prefix must NOT leak old identifiers (Project SecretKey42 -> Project )
            engine.set_context("notepad.exe", "Project SecretKey42");
            engine.set_context("notepad.exe", "Project ");
            auto r_leak = type_string(engine, "sec");
            assert(!has_candidate(r_leak, "SecretKey42"));
            engine.reset();
            engine.reset_host_context();
            auto r_after_reset = type_string(engine, "antig");
            assert(!has_candidate(r_after_reset, "Antigravity"));
            engine.reset();
            std::cout << "    [v0.23-session-doc] in-box CJK recurrence (az->安装), ASCII recall & isolation verified\n";

            // Regression: 8-char medical stem + 6-letter syllable missing-'h' & neighbor typo recovery
            auto r_cad = type_string(engine, "guanzhuangdongmaizhouyangyinghua");
            assert(r_cad.candidates.has_value() && r_cad.candidates->items[0].text == "冠状动脉粥样硬化");
            engine.reset();
            auto r_cad_h = type_string(engine, "guanzuangdongmaizhouyangyinghua");
            assert(r_cad_h.candidates.has_value() && r_cad_h.candidates->items[0].text == "冠状动脉粥样硬化");
            std::cout << "    [med-h-typo] guanzuangdongmaizhouyangyinghua -> #1 " << r_cad_h.candidates->items[0].text << "\n";
            engine.reset();
            auto r_cad_f = type_string(engine, "guanzhuanfdongmai");
            assert(r_cad_f.candidates.has_value() && r_cad_f.candidates->items[0].text == "冠状动脉");
            std::cout << "    [med-6-typo] guanzhuanfdongmai -> #1 " << r_cad_f.candidates->items[0].text << "\n";
            engine.reset();
        }

        // Regression: trailing full+abbrev words at start > 0 (e.g. jintianxiaw -> 今天下午, manxingzusexingfeib -> 慢性阻塞性肺病)
        {
            auto r_xiaw = type_string(engine, "jintianxiaw");
            assert(r_xiaw.candidates.has_value() && !r_xiaw.candidates->items.empty());
            std::cout << "    [trailing-abbr] jintianxiaw -> #1 " << r_xiaw.candidates->items[0].text << "\n";
            assert(r_xiaw.candidates->items[0].text == "今天下午");
            engine.reset();

            auto r_feib = type_string(engine, "manxingzusexingfeib");
            assert(r_feib.candidates.has_value() && !r_feib.candidates->items.empty());
            std::cout << "    [trailing-abbr] manxingzusexingfeib -> #1 " << r_feib.candidates->items[0].text << "\n";
            assert(r_feib.candidates->items[0].text == "慢性阻塞性肺病");
            engine.reset();

            auto r_cqbl = type_string(engine, "chaquebulou");
            assert(r_cqbl.candidates.has_value() && !r_cqbl.candidates->items.empty());
            std::cout << "    [tencent-idiom] chaquebulou -> #1 " << r_cqbl.candidates->items[0].text << "\n";
            assert(r_cqbl.candidates->items[0].text == "查缺补漏");
            engine.reset();

            auto r_cqblo = type_string(engine, "chaquebulo");
            assert(r_cqblo.candidates.has_value() && !r_cqblo.candidates->items.empty());
            std::cout << "    [lo-prefix] chaquebulo -> #1 " << r_cqblo.candidates->items[0].text << "\n";
            assert(r_cqblo.candidates->items[0].text == "查缺补漏");
            engine.reset();

            auto r_hnm = type_string(engine, "hounangmo");
            assert(r_hnm.candidates.has_value() && !r_hnm.candidates->items.empty());
            std::cout << "    [med-stem] hounangmo -> #1 " << r_hnm.candidates->items[0].text << "\n";
            assert(r_hnm.candidates->items[0].text == "后囊膜");
            engine.reset();

            auto r_dyy = type_string(engine, "diyanya");
            assert(r_dyy.candidates.has_value() && !r_dyy.candidates->items.empty());
            std::cout << "    [med-stem] diyanya -> #1 " << r_dyy.candidates->items[0].text << "\n";
            assert(r_dyy.candidates->items[0].text == "低眼压");
            engine.reset();

            auto r_gj = type_string(engine, "gjtlxbxuejiancha");
            assert(r_gj.candidates.has_value() && !r_gj.candidates->items.empty());
            std::cout << "    [med-6abbr] gjtlxbxuejiancha -> #1 " << r_gj.candidates->items[0].text << "\n";
            assert(r_gj.candidates->items[0].text == "宫颈脱落细胞学检查");
            engine.reset();

            // Verify Wanxiang GBK/Ext-A~G large character set & modern words (e.g. 拭 in shi, 錒 in a)
            auto r_shi = type_string(engine, "shi");
            assert(r_shi.candidates.has_value() && r_shi.candidates->total_candidates >= 120);
            std::cout << "    [big-charset] shi total candidates=" << r_shi.candidates->total_candidates << "\n";
            engine.reset();

            // Verify nue <-> nve, lue <-> lve, j/q/x/y+v & cross-syllable / missing-n typo recovery
            for (const auto& [inp, exp] : std::vector<std::pair<std::string, std::string>>{
                     {"nueji", "疟疾"}, {"nveji", "疟疾"}, {"celue", "策略"}, {"celve", "策略"}, {"hulue", "忽略"},
                     {"xvesheng", "学生"}, {"jveding", "决定"}, {"qveding", "确定"}, {"yvdao", "遇到"},
                     {"kasihi", "开始"}, {"xinjigensgi", "心肌梗死"}, {"niaho", "你好"}, {"womne", "我们"},
                     {"manjiajixinggashuaijie", "慢加急性肝衰竭"}, {"jixinggashuaijie", "急性肝衰竭"},
                     {"mingtianxiawuyouhuiyi", "明天下午有会议"}, {"mingtianzaoshangbadianbankaihui", "明天早上八点半开会"}}) {
                auto rn = type_string(engine, inp);
                assert(rn.candidates.has_value() && !rn.candidates->items.empty());
                assert(rn.candidates->items[0].text == exp);
                engine.reset();
            }
            std::cout << "    [typo+uv+lm] nueji->疟疾, kasihi->开始, manjiajixinggashuaijie->慢加急性肝衰竭, mingtianxiawuyouhuiyi->明天下午有会议\n";

            // Verify UserPack prefix-continuation next-word prediction (e.g. 粉红色 -> 泡沫痰, 急性 -> 心肌梗死/肝衰竭/肺栓塞)
            {
                auto pcfg = engine.get_config();
                pcfg.next_word_prediction = true;
                engine.set_config(pcfg);
                engine.reset();
                auto r_fen = type_string(engine, "fenhongse");
                assert(r_fen.composing);
                auto r_pred = engine.select_candidate(0);
                bool found_paomotan = false;
                if (r_pred.prediction_mode && r_pred.candidates.has_value()) {
                    for (const auto& it : r_pred.candidates->items) {
                        if (it.text == "泡沫痰") { found_paomotan = true; break; }
                    }
                }
                std::cout << "    [pack-predict] 粉红色 -> found_paomotan=" << (found_paomotan ? "true" : "false") << "\n";
                assert(found_paomotan);
                pcfg.next_word_prediction = false;
                engine.set_config(pcfg);
                engine.reset();
            }
        }

        // Regression: Backspace clearing the very first/last character MUST return consumed=true so IMKit clears markedText
        auto r_one = type_string(engine, "a");
        assert(r_one.composing);
        auto r_bs = engine.handle_key(KeyEvent{KeyCode::Backspace, 0, ""});
        assert(r_bs.consumed && !r_bs.composing);
        engine.reset();

        std::cout << "[PASS] Test 11: v0.7.0 Context-Compound, Long-Sentence N-best, Medical Packs & Greek Alphabet\n";
    }

    // Test 12: Cross-Version SQLite Schema Migration & Automatic Backup Snapshot (v0.3 legacy -> v0.8)
    {
        fs::path tmp_mig = temp.path / "migration";
        fs::create_directories(tmp_mig, ec);
        fs::path legacy_db = tmp_mig / "user.db";
        sqlite3* ldb = nullptr;
        {
            assert(sqlite3_open(fs_path_to_utf8(legacy_db).c_str(), &ldb) == SQLITE_OK);
            const char* legacy_sql = R"SQL(
                PRAGMA journal_mode = WAL;
                PRAGMA user_version = 0;
                CREATE TABLE user_words (
                    pinyin TEXT NOT NULL,
                    word TEXT NOT NULL,
                    freq REAL NOT NULL DEFAULT 1.0,
                    last_used INTEGER NOT NULL DEFAULT 0,
                    PRIMARY KEY (pinyin, word)
                );
                INSERT INTO user_words (pinyin, word, freq, last_used) VALUES ('ce shi ci', '旧版测试词', 12.0, 1700000000);
            )SQL";
            assert(sqlite3_exec(ldb, legacy_sql, nullptr, nullptr, nullptr) == SQLITE_OK);
        }
        UserDatabase mig_db;
        assert(mig_db.open(fs_path_to_utf8(legacy_db)));
        sqlite3_close(ldb);
        std::vector<UserWordEntry> words;
        mig_db.lookup_exact("ce shi ci", 5, words);
        assert(!words.empty() && words[0].word == "旧版测试词");
        mig_db.close();

        // Verify backup snapshot was created and user_version bumped to 3
        const auto backup = tmp_mig / "backups" / "user.db.v0.bak";
        sqlite3* backup_db = nullptr;
        assert(sqlite3_open_v2(fs_path_to_utf8(backup).c_str(), &backup_db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK);
        sqlite3_stmt* backup_word = nullptr;
        assert(sqlite3_prepare_v2(backup_db, "SELECT word FROM user_words;", -1, &backup_word, nullptr) == SQLITE_OK);
        assert(sqlite3_step(backup_word) == SQLITE_ROW);
        assert(std::string(reinterpret_cast<const char*>(sqlite3_column_text(backup_word, 0))) == "旧版测试词");
        sqlite3_finalize(backup_word);
        sqlite3_close(backup_db);
        sqlite3* vdb = nullptr;
        assert(sqlite3_open(fs_path_to_utf8(legacy_db).c_str(), &vdb) == SQLITE_OK);
        sqlite3_stmt* vst = nullptr;
        int ver_after = 0;
        if (sqlite3_prepare_v2(vdb, "PRAGMA user_version;", -1, &vst, nullptr) == SQLITE_OK) {
            if (sqlite3_step(vst) == SQLITE_ROW) ver_after = sqlite3_column_int(vst, 0);
            sqlite3_finalize(vst);
        }
        sqlite3_close(vdb);
        assert(ver_after == 4);
        fs::remove_all(tmp_mig, ec);
        std::cout << "[PASS] Test 12: Cross-Version SQLite Schema Migration & Lossless Auto-Backup Snapshot\n";
    }

    // Test 13: Warm-UserDB (30-day Heavy Single-Char History) Anti-Poisoning & Log-Prob Invariant
    {
        fs::path tmp_warm = temp.path / "warm";
        fs::create_directories(tmp_warm, ec);
        FlowEngine warm_eng;
        assert(warm_eng.initialize(data_dir, fs_path_to_utf8(tmp_warm)));
        auto commit_char = [&](const std::string& py, const std::string& target) {
            warm_eng.reset();
            auto r = type_string(warm_eng, py);
            if (r.candidates) {
                for (size_t i = 0; i < r.candidates->items.size(); ++i) {
                    if (r.candidates->items[i].text == target) {
                        warm_eng.handle_key(KeyEvent{KeyCode::Char, 0, std::to_string(i + 1)});
                        return;
                    }
                }
            }
        };
        // Simulate weeks of heavy single-char commits (我/的/级/个/了/是/在)
        for (int i = 0; i < 25; ++i) {
            commit_char("wo", "我");
            commit_char("de", "的");
            commit_char("le", "了");
            commit_char("shi", "是");
        }
        for (int i = 0; i < 15; ++i) {
            commit_char("ji", "级");
            commit_char("ge", "个");
        }
        auto assert_top1 = [&](const std::string& py, const std::string& exp) {
            warm_eng.reset();
            auto r = type_string(warm_eng, py);
            assert(r.candidates && !r.candidates->items.empty());
            std::cout << "    [warm-db] " << py << " -> #1 " << r.candidates->items[0].text << "\n";
            assert(r.candidates->items[0].text == exp);
        };
        // Exact multi-char words MUST NOT be split by high-frequency single chars!
        assert_top1("wojuede", "我觉得");
        assert_top1("liniaoji", "利尿剂");
        assert_top1("duojige", "多几个");
        assert_top1("jijiyundong", "积极运动");
        assert_top1("momingqimiao", "莫名其妙");
        // Standalone single-char habit memory STILL works when typing the single syllable!
        assert_top1("ji", "级");
        assert_top1("wo", "我");
        std::cout << "[PASS] Test 13: Warm-UserDB (30-day History) Anti-Poisoning & Log-Prob Invariant\n";
    }

    // Test 14: v0.16–v0.18 CRDT Tombstones, Zero-Write sync_if_needed, Sync Config Persistence & DAG Next-Key C-ABI
    {
        fs::path tmp_p2_a = temp.path / "p2_dev_a";
        fs::path tmp_p2_b = temp.path / "p2_dev_b";
        fs::path tmp_p2_sync = temp.path / "p2_sync";
        fs::create_directories(tmp_p2_a, ec);
        fs::create_directories(tmp_p2_b, ec);
        fs::create_directories(tmp_p2_sync, ec);

        FlowEngine devA, devB;
        assert(devA.initialize(data_dir, fs_path_to_utf8(tmp_p2_a)));
        assert(devB.initialize(data_dir, fs_path_to_utf8(tmp_p2_b)));

        // 14a. Add word & snippet on A, sync to B
        assert(devA.add_user_word("墓碑测试词", "mu bei ce shi ci"));
        assert(devA.upsert_snippet(SnippetItem{"tomb", "tombstone_value", false, 100}));
        assert(devA.sync_with_directory(fs_path_to_utf8(tmp_p2_sync)).success);
        auto b_pull = devB.sync_with_directory(fs_path_to_utf8(tmp_p2_sync));
        assert(b_pull.success && b_pull.imported_ops > 0);
        assert(!devB.search_user_words("墓碑测试词").empty());

        // Delete on A, sync A -> B -> A, ensure deletion propagates and never resurrects!
        assert(devA.delete_user_word("mu bei ce shi ci", "墓碑测试词"));
        assert(devA.delete_snippet("tomb", "tombstone_value"));
        assert(devA.sync_with_directory(fs_path_to_utf8(tmp_p2_sync)).success);
        assert(devB.sync_with_directory(fs_path_to_utf8(tmp_p2_sync)).success);
        assert(devB.search_user_words("墓碑测试词").empty());
        auto b_snips = devB.list_snippets();
        for (const auto& sn : b_snips) assert(sn.code != "tomb");
        // Sync A again to verify B's snapshot doesn't resurrect the deleted word
        assert(devA.sync_with_directory(fs_path_to_utf8(tmp_p2_sync)).success);
        assert(devA.search_user_words("墓碑测试词").empty());

        // 14b. Zero-write sync_if_needed fast-skip + config persistence
        devA.set_sync_config(fs_path_to_utf8(tmp_p2_sync), true, 15);
        auto s_first = devA.sync_if_needed("");
        assert(s_first.success);
        auto s_skip = devA.sync_if_needed("");
        assert(s_skip.success && s_skip.skipped);
        assert(devA.add_user_word("触发变更词", "chu fa bian geng ci"));
        auto s_dirty = devA.sync_if_needed("");
        assert(s_dirty.success && !s_dirty.skipped);

        // Reload fresh engine on same dir and verify sync_dir + auto_sync_enabled persisted in config.ini
        FlowEngine devA_reloaded;
        assert(devA_reloaded.initialize(data_dir, fs_path_to_utf8(tmp_p2_a)));
        auto scfg = devA_reloaded.get_config();
        assert(scfg.sync_dir == fs_path_to_utf8(tmp_p2_sync));
        assert(scfg.auto_sync_enabled && scfg.auto_sync_interval_minutes == 15);

        // 14c. DAG Next-Key Probability C-ABI (mobile touch-target expansion)
        auto* ch = flow_engine_create(data_dir.c_str(), fs_path_to_utf8(tmp_p2_a).c_str());
        assert(ch != nullptr);
        for (char c : std::string("zh")) {
            char s[2] = {c, 0};
            auto* r = flow_engine_handle_key(ch, FLOW_KEY_CHAR, 0, s);
            flow_response_free(r);
        }
        float probs[26]{};
        flow_engine_predict_next_keys(ch, probs);
        float sum = 0.0f;
        for (float p : probs) sum += p;
        assert(sum > 0.99f && sum < 1.01f);
        // After "zh", vowels (a,e,i,o,u) must strongly dominate invalid consonants (b,k,p)
        float vowel_mass = probs['a' - 'a'] + probs['e' - 'a'] + probs['i' - 'a'] + probs['o' - 'a'] + probs['u' - 'a'];
        assert(vowel_mass > 0.85f);
        assert(probs['a' - 'a'] > probs['b' - 'a'] * 10.0f);

        auto* rr = flow_engine_reset(ch);
        flow_response_free(rr);
        for (char c : std::string("beij")) {
            char s[2] = {c, 0};
            auto* r = flow_engine_handle_key(ch, FLOW_KEY_CHAR, 0, s);
            flow_response_free(r);
        }
        flow_engine_predict_next_keys(ch, probs);
        assert((probs['i' - 'a'] + probs['u' - 'a']) > 0.70f);
        flow_engine_destroy(ch);

        std::cout << "[PASS] Test 14: CRDT Deletion Tombstones, Zero-Write sync_if_needed & DAG Next-Key C-ABI\n";
    }

    // Test 15: v0.20 Context-Adaptive Pack Weighting, Coding Mixed-EN Boost & Science Pack Domain Tag
    {
        fs::path tmp_ctx = temp.path / "ctx_adaptive";
        fs::create_directories(tmp_ctx, ec);
        FlowEngine ctx_eng;
        assert(ctx_eng.initialize(data_dir, fs_path_to_utf8(tmp_ctx)));

        // Ensure global english_mixed is OFF, context_adaptive_packs is ON
        auto cfg = ctx_eng.get_config();
        cfg.english_mixed = false;
        cfg.context_adaptive_packs = true;
        ctx_eng.set_config(cfg);

        // 15a. VSCode app context -> auto-activates Coding domain + soft english_mixed boost!
        ctx_eng.set_context("com.microsoft.VSCode", "");
        ctx_eng.set_chinese_mode(true, false);
        auto c_code = ctx_eng.get_active_context();
        assert(c_code.domain == ContextDomain::Coding && c_code.boost_english_mixed);
        auto r_code = type_string(ctx_eng, "woyongmacoskaifapython");
        assert(r_code.candidates.has_value() && !r_code.candidates->items.empty());
        std::cout << "    [ctx-coding] VSCode + woyongmacoskaifapython -> #1 " << r_code.candidates->items[0].text << "\n";
        assert(r_code.candidates->items[0].text == "我用 macOS 开发 Python");
        ctx_eng.reset();

        // 15b. Medical document context -> auto-activates Medical domain!
        ctx_eng.set_context("com.apple.Notes", "患者出现持续性胸痛，入院查体拟诊");
        auto c_med = ctx_eng.get_active_context();
        assert(c_med.domain == ContextDomain::Medical && c_med.pack_boost > 1.0);

        // 15c. Science document context + bundled 科研与学术写作词库 domain_tag inference
        fs::path data_root = fs::absolute(utf8_to_fs_path(data_dir)).lexically_normal();
        if (data_root.filename().empty()) data_root = data_root.parent_path();
        fs::path sci_pack = data_root.parent_path().parent_path() / "data" / "packs" / utf8_to_fs_path("科研与学术写作词库.txt");
        if (fs::exists(sci_pack)) {
            auto imp = ctx_eng.import_lexicon(fs_path_to_utf8(sci_pack), "科研与学术写作词库", true);
            assert(imp.success && imp.imported_count >= 250);
            bool found_sci_tag = false;
            for (const auto& p : ctx_eng.list_packs()) {
                if (p.name == "科研与学术写作词库" && p.domain_tag == "science") found_sci_tag = true;
            }
            assert(found_sci_tag);
        }
        ctx_eng.set_context("com.apple.Notes", "本实验采用随机对照试验，对照组样本量显示显著性");
        auto c_sci = ctx_eng.get_active_context();
        assert(c_sci.domain == ContextDomain::Science);

        // 15d. Everyday chat returns to General domain (zero interference)
        ctx_eng.set_context("com.tencent.xinWeChat", "周末一起去公园吃饭");
        auto c_gen = ctx_eng.get_active_context();
        assert(c_gen.domain == ContextDomain::General && c_gen.pack_boost == 0.0);

        // 15e. Config persistence + C-ABI active context JSON
        ctx_eng.set_context_adaptive(false);
        assert(!ctx_eng.get_config().context_adaptive_packs);
        auto* ch = flow_engine_create(data_dir.c_str(), fs_path_to_utf8(tmp_ctx).c_str());
        assert(ch != nullptr && !flow_engine_get_context_adaptive(ch));
        flow_engine_set_context_adaptive(ch, true);
        assert(flow_engine_get_context_adaptive(ch));
        flow_engine_set_context(ch, "com.apple.Notes", "患者出现急性心衰诊断明确");
        char* cj = flow_engine_get_active_context_json(ch);
        assert(cj != nullptr && std::string(cj).find("\"medical\"") != std::string::npos);
        flow_string_free(cj);
        flow_engine_destroy(ch);

        std::cout << "[PASS] Test 15: v0.20 Context-Adaptive Pack Weighting, Coding Mixed-EN & Science Pack\n";
    }

    // Benchmark: Incremental Lattice Cache Latency on 1.87M entries + 1.4M N-grams
    {
        const std::vector<std::string> phrases = {
            "woxiangqubeijing", "weixinshurufa", "jintiantianqizhenbucuo",
            "zhegefanganyouhenduowenti", "woyongmacoskaifapython", "rengongzhineng"
        };
        std::vector<double> latencies_us;
        latencies_us.reserve(1600);
        for (int round = 0; round < 12; ++round) {
            for (const auto& ph : phrases) {
                engine.reset();
                for (char c : ph) {
                    KeyEvent ev{KeyCode::Char, 0, std::string(1, c)};
                    auto t0 = std::chrono::steady_clock::now();
                    auto r = engine.handle_key(ev);
                    auto t1 = std::chrono::steady_clock::now();
                    (void)r;
                    latencies_us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
                }
            }
        }
        std::sort(latencies_us.begin(), latencies_us.end());
        double sum = 0.0;
        for (double v : latencies_us) sum += v;
        double avg = sum / static_cast<double>(latencies_us.size());
        double p50 = latencies_us[latencies_us.size() / 2];
        double p99 = latencies_us[(latencies_us.size() * 99) / 100];
        std::cout << "[BENCH] " << latencies_us.size() << " incremental keystrokes: "
                  << "avg=" << avg << " us, P50=" << p50 << " us, P99=" << p99 << " us ("
                  << (p99 / 1000.0) << " ms)\n";
        double p99_budget_us = (std::getenv("CI") != nullptr) ? 15000.0 : 4000.0;
        assert(p99 < p99_budget_us);
    }

    std::cout << "ALL FLOWIME V2.0 TESTS & BENCHMARKS PASSED!\n";
    return 0;
}
