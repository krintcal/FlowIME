#include "flowime/engine.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace flowime;

struct EvalCase {
    std::string category;
    std::string input;
    std::string expected;
    bool need_english_mixed = false;
};

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: bench_accuracy <data_dir>\n";
        return 1;
    }
    std::string data_dir = argv[1];
    std::string tmp_user = (std::filesystem::temp_directory_path() / "flowime_bench_acc_user").string();
    std::error_code ec;
    std::filesystem::remove_all(tmp_user, ec);

    FlowEngine eng;
    if (!eng.initialize(data_dir, tmp_user)) {
        std::cerr << "Failed to initialize engine\n";
        return 1;
    }

    const std::vector<EvalCase> cases = {
        // 1. 日常口语长句 (30)
        {"日常口语", "jintiantianqizhenbucuo", "今天天气真不错"},
        {"日常口语", "woxiangqubeijing", "我想去北京"},
        {"日常口语", "wobuzhidao", "我不知道"},
        {"日常口语", "zhegefanganyouhenduowenti", "这个方案有很多问题"},
        {"日常口语", "mingtianxiawuyoushijianma", "明天下午有时间吗"},
        {"日常口语", "buhaoyisiwolaichile", "不好意思我来迟了"},
        {"日常口语", "meiguanxixiacizhuyijiuxing", "没关系下次注意就行"},
        {"日常口语", "jintianwanshangchishenme", "今天晚上吃什么"},
        {"日常口语", "niyoukongbangkanyixia", "你有空帮看一下"},
        {"日常口语", "zhegecikutailanle", "这个词库太烂了"},
        {"日常口语", "woyijingfageinile", "我已经发给你了"},
        {"日常口语", "nishiweishenmezheyangshuo", "你是为什么这样说"},
        {"日常口语", "chabuduokeyijieshule", "差不多可以结束了"},
        {"日常口语", "womenshenmeshihouchufa", "我们什么时候出发"},
        {"日常口语", "zhejianshizhendemeibanfa", "这件事真的没办法"},
        {"日常口语", "xiexienidebangzhu", "谢谢你的帮助"},
        {"日常口语", "woxianzaijiuguoqu", "我现在就过去"},
        {"日常口语", "dengyixiawomashanghao", "等一下我马上好"},
        {"日常口语", "nizaiganshenmene", "你在干什么呢"},
        {"日常口语", "jintianzhendehaoleia", "今天真的好累啊"},
        {"日常口语", "suibianbawodouhaode", "随便吧我都好的"},
        {"日常口语", "zhegejiagehaihaoba", "这个价格还好吧"},
        {"日常口语", "wozhendehenxihuannia", "我真的很喜欢你啊"},
        {"日常口语", "buyongkeqiwomenjiushi", "不用客气我们就是"},
        {"日常口语", "mingtianzaoshangjiudian", "明天早上九点"},
        {"日常口语", "zhegedongxizenmeyong", "这个东西怎么用"},
        {"日常口语", "meishidenibuyongdanxin", "没事的你不用担心"},
        {"日常口语", "gangcaishibushicuole", "刚才是不是错了"},
        {"日常口语", "zuijinzhendemangsile", "最近真的忙死了"},
        {"日常口语", "queshishiyigewenti", "确实是一个问题"},

        // 2. 办公与现代高频词 (20)
        {"办公现代", "weixinshurufa", "微信输入法"},
        {"办公现代", "sougoushurufa", "搜狗输入法"},
        {"办公现代", "xiaohongshu", "小红书"},
        {"办公现代", "pinduoduo", "拼多多"},
        {"办公现代", "xinnengyuanqiche", "新能源汽车"},
        {"办公现代", "rengongzhineng", "人工智能"},
        {"办公现代", "damoxing", "大模型"},
        {"办公现代", "qingxujiazhi", "情绪价值"},
        {"办公现代", "xingjiabi", "性价比"},
        {"办公现代", "xianyanbao", "显眼包"},
        {"办公现代", "dagongren", "打工人"},
        {"办公现代", "meimaobing", "没毛病"},
        {"办公现代", "dabuchulai", "打不出来"},
        {"办公现代", "xiangmujindu", "项目进度"},
        {"办公现代", "xuqiupingshen", "需求评审"},
        {"办公现代", "shujukubiaoge", "数据库表格"},
        {"办公现代", "kuapingtai", "跨平台"},
        {"办公现代", "xitongshezhi", "系统设置"},
        {"办公现代", "woyongmacoskaifapython", "我用 macOS 开发 Python", true},
        {"办公现代", "banbenfabu", "版本发布"},

        // 3. 医学与专业术语 (15)
        {"医学专业", "shuanse", "栓塞"},
        {"医学专业", "shuansai", "栓塞"},
        {"医学专业", "feishuanse", "肺栓塞"},
        {"医学专业", "feishuansai", "肺栓塞"},
        {"医学专业", "jixingfeixueshuanshuansaizheng", "急性肺血栓栓塞症"},
        {"医学专业", "shenjingmaixueshuan", "深静脉血栓"},
        {"医学专业", "xiazhishenjingmaixueshuan", "下肢深静脉血栓"},
        {"医学专业", "gaoningzhuangtai", "高凝状态"},
        {"医学专业", "kangningzhiliao", "抗凝治疗"},
        {"医学专业", "rongshuanzhiliao", "溶栓治疗"},
        {"医学专业", "xinjigengsai", "心肌梗塞"},
        {"医学专业", "naoshuansai", "脑栓塞"},
        {"医学专业", "lifashaban", "利伐沙班"},
        {"医学专业", "huafalin", "华法林"},
        {"医学专业", "asipilin", "阿司匹林"},

        // 4. 拼写纠错：漏键 + 邻键 + 倒序 + 多敲 (20)
        {"拼写纠错", "weixingshurifa", "微信输入法"},
        {"拼写纠错", "weixim", "微信"},
        {"拼写纠错", "wexiin", "微信"},
        {"拼写纠错", "sogoushurufa", "搜狗输入法"},
        {"拼写纠错", "niaho", "你好"},
        {"拼写纠错", "zhognwen", "中文"},
        {"拼写纠错", "wexin", "微信"},
        {"拼写纠错", "shrufa", "输入法"},
        {"拼写纠错", "beijng", "北京"},
        {"拼写纠错", "jintan", "今天"},
        {"拼写纠错", "mingtan", "明天"},
        {"拼写纠错", "xihun", "喜欢"},
        {"拼写纠错", "pengyu", "朋友"},
        {"拼写纠错", "dianao", "电脑"},
        {"拼写纠错", "sheme", "什么"},
        {"拼写纠错", "zenm", "怎么"},
        {"拼写纠错", "buhaoyis", "不好意思"},
        {"拼写纠错", "meiguanx", "没关系"},
        {"拼写纠错", "zhida", "知道"},
        {"拼写纠错", "wimen", "我们"},

        // 5. 高频简拼与常用排序 (15)
        {"简拼排序", "dd", "等等"},
        {"简拼排序", "wx", "微信"},
        {"简拼排序", "zg", "中国"},
        {"简拼排序", "bj", "北京"},
        {"简拼排序", "sh", "上海"},
        {"简拼排序", "shide", "是的"},
        {"简拼排序", "haode", "好的"},
        {"简拼排序", "zhende", "真的"},
        {"简拼排序", "ji", "几"},
        {"简拼排序", "ai", "爱"},
        {"简拼排序", "yes", "也是"},
        {"简拼排序", "li;m", "李"},
        {"简拼排序", "he;s", "河"},
        {"简拼排序", "fangan", "方案"},
        {"简拼排序", "xian", "先"},

        // 6. 进阶现代长句与高频场景 (25)
        {"日常口语", "nizaijiahaishizaigongsi", "你在家还是在公司"},
        {"日常口语", "jintianxiabanhouyiqichifan", "今天下班后一起吃饭"},
        {"日常口语", "zhegedianyingzhendehaokan", "这个电影真的好看"},
        {"日常口语", "qingwenxianzaishijidian", "请问现在是几点"},
        {"日常口语", "womingtianzaiquzhaoni", "我明天再去找你"},
        {"日常口语", "niyoumeiyoushoudaoxiaoxi", "你有没有收到消息"},
        {"日常口语", "zhegefangfazhendehenhaoyong", "这个方法真的很好用"},
        {"日常口语", "womenxiagezhouyiqikaihui", "我们下个周一起开会"},
        {"日常口语", "xiexieniyizhiyilaidezhichi", "谢谢你一直以来的支持"},
        {"日常口语", "jintianfengtaiyoudianleng", "今天风太有点冷"},
        {"办公现代", "shurufajingdu", "输入法精度"},
        {"办公现代", "yonghutiyan", "用户体验"},
        {"办公现代", "shujutongbu", "数据同步"},
        {"办公现代", "yunduanbeifen", "云端备份"},
        {"办公现代", "kaiyuanxiangmu", "开源项目"},
        {"办公现代", "daimashencha", "代码审查"},
        {"办公现代", "xingnengyouhua", "性能优化"},
        {"办公现代", "ceshiyongli", "测试用例"},
        {"办公现代", "fabuliucheng", "发布流程"},
        {"办公现代", "kuaisuxiangying", "快速响应"},
        {"医学专业", "jixingxinjigengsi", "急性心肌梗死"},
        {"医学专业", "gaoxueya", "高血压"},
        {"医学专业", "tangniaobing", "糖尿病"},
        {"医学专业", "dongmaiyinghua", "动脉硬化"},
        {"医学专业", "xindianjiancha", "心电检查"},
    };

    struct CatStat { int total = 0, top1 = 0, top3 = 0; };
    std::vector<std::string> cat_order = {"日常口语", "办公现代", "医学专业", "拼写纠错", "简拼排序"};
    std::unordered_map<std::string, CatStat> stats;
    std::vector<double> key_lat_us;
    std::vector<std::string> misses;

    auto base_cfg = eng.get_config();
    for (const auto& tc : cases) {
        auto cfg = base_cfg;
        cfg.english_mixed = tc.need_english_mixed;
        eng.set_config(cfg);
        eng.reset();

        EngineResponse r;
        for (char c : tc.input) {
            auto t0 = std::chrono::steady_clock::now();
            r = eng.handle_key(KeyEvent{KeyCode::Char, 0, std::string(1, c)});
            auto t1 = std::chrono::steady_clock::now();
            key_lat_us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }

        auto& st = stats[tc.category];
        st.total++;
        int rank = -1;
        std::string got1 = "(none)";
        if (r.candidates && !r.candidates->items.empty()) {
            got1 = r.candidates->items[0].text;
            for (size_t i = 0; i < r.candidates->items.size(); ++i) {
                if (r.candidates->items[i].text == tc.expected) {
                    rank = static_cast<int>(i) + 1;
                    break;
                }
            }
        }
        if (rank == 1) st.top1++;
        if (rank >= 1 && rank <= 3) st.top3++;
        if (rank != 1) {
            misses.push_back("  [" + tc.category + "] " + tc.input + " -> got #" +
                             (rank > 0 ? std::to_string(rank) : "MISS") + " (top1=" + got1 + ", exp=" + tc.expected + ")");
        }
    }

    int all_tot = 0, all_t1 = 0, all_t3 = 0;
    std::cout << "\n================ FlowIME 100-Case Golden Accuracy Benchmark ================\n";
    for (const auto& cat : cat_order) {
        const auto& s = stats[cat];
        all_tot += s.total; all_t1 += s.top1; all_t3 += s.top3;
        std::cout << "  " << cat << ": Top-1 = " << s.top1 << "/" << s.total
                  << " (" << std::fixed << std::setprecision(1) << (100.0 * s.top1 / std::max(1, s.total)) << "%)"
                  << ", Top-3 = " << s.top3 << "/" << s.total
                  << " (" << (100.0 * s.top3 / std::max(1, s.total)) << "%)\n";
    }
    std::cout << "  --------------------------------------------------------------------------\n";
    std::cout << "  OVERALL: Top-1 = " << all_t1 << "/" << all_tot
              << " (" << (100.0 * all_t1 / std::max(1, all_tot)) << "%)"
              << ", Top-3 = " << all_t3 << "/" << all_tot
              << " (" << (100.0 * all_t3 / std::max(1, all_tot)) << "%)\n";

    std::sort(key_lat_us.begin(), key_lat_us.end());
    double sum = 0; for (double v : key_lat_us) sum += v;
    double avg = sum / std::max<size_t>(1, key_lat_us.size());
    double p50 = key_lat_us[key_lat_us.size() / 2];
    double p99 = key_lat_us[(key_lat_us.size() * 99) / 100];
    std::cout << "  LATENCY (" << key_lat_us.size() << " keystrokes): avg=" << (avg / 1000.0)
              << " ms, P50=" << (p50 / 1000.0) << " ms, P99=" << (p99 / 1000.0) << " ms\n";
    std::cout << "============================================================================\n";
    if (!misses.empty()) {
        std::cout << "Misses / Non-Top1 (" << misses.size() << "):\n";
        for (const auto& m : misses) std::cout << m << "\n";
    }
    return 0;
}
