#ifdef NDEBUG
#undef NDEBUG
#endif
#include "flowime/engine.hpp"
#include "flowime/utf8_path.hpp"
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace flowime;

struct StressCase {
    std::string category;
    std::string ctx;      // optional preceding text (unbroken clause)
    std::string pinyin;
    std::string expected;
    bool top3_ok = false; // true if acceptable in top-3 (e.g. ambiguous 2-letter abbrevs or mixed abbrevs)
};

int main(int argc, char** argv) {
    std::string data_dir = (argc >= 2) ? argv[1] : "build/data";
    fs::path tmp_user = fs::temp_directory_path() / "flowime_stress_bench_user";
    std::error_code ec;
    fs::remove_all(tmp_user, ec);
    fs::create_directories(tmp_user, ec);

    FlowEngine engine;
    if (!engine.initialize(data_dir, tmp_user.string())) {
        std::cerr << "Failed to initialize FlowEngine\n";
        return 1;
    }

    // Load medical & drug packs if available to mirror real user environment
    fs::path data_root = fs::absolute(utf8_to_fs_path(data_dir)).lexically_normal();
    if (data_root.filename().empty()) data_root = data_root.parent_path();
    fs::path repo_root = data_root.parent_path().parent_path();
    fs::path med_txt = repo_root / "data" / "packs" / utf8_to_fs_path("医学临床综合词库.txt");
    fs::path drug_txt = repo_root / "data" / "packs" / utf8_to_fs_path("临床药品与原研药词库.txt");
    if (fs::exists(med_txt)) engine.import_lexicon(fs_path_to_utf8(med_txt), "医学临床综合词库", true);
    if (fs::exists(drug_txt)) engine.import_lexicon(fs_path_to_utf8(drug_txt), "临床药品与原研药词库", true);

    auto cfg = engine.get_config();
    cfg.next_word_prediction = false;
    engine.set_config(cfg);

    std::vector<StressCase> cases;

    // 1. Everyday 3-6 char colloquial phrases (non-lexicon Viterbi compositions & -n/-g endings)
    const std::vector<std::pair<std::string, std::string>> colloquial = {
        {"henrichang", "很日常"}, {"zuomanren", "坐满人"}, {"haomingku", "好命苦"}, {"tailipu", "太离谱"},
        {"meikandong", "没看懂"}, {"gangchiwan", "刚吃完"}, {"qumaicai", "去买菜"}, {"kuaidaole", "快到了"},
        {"dengyixia", "等一下"}, {"fageiwo", "发给我"}, {"xiewanle", "写完了"}, {"youdianka", "有点卡"},
        {"dabuchu", "打不出"}, {"kanbuqing", "看不清"}, {"shuibuzhao", "睡不着"}, {"xiangbutong", "想不通"},
        {"chabuduo", "差不多"}, {"laibuji", "来不及"}, {"shoubule", "受不了"}, {"yongbuliao", "用不了"},
        {"gaobuding", "搞不定"}, {"zhenbucuo", "真不错"}, {"haikeyi", "还可以"}, {"butaixing", "不太行"},
        {"meishayong", "没啥用"}, {"zenmenong", "怎么弄"}, {"zainaer", "在哪儿"}, {"duoshaoqian", "多少钱"},
        {"jidianzhong", "几点钟"}, {"mingtianjian", "明天见"}, {"xiazhouzaishuo", "下周再说"}, {"wokankan", "我看看"},
        {"nixianmang", "你先忙"}, {"woyejuede", "我也觉得"}, {"buhuiyou", "不会有"}, {"meishijian", "没时间"},
        {"henfangbian", "很方便"}, {"henhaoyong", "很好用"}, {"henmafan", "很麻烦"}, {"henqiguai", "很奇怪"},
        {"henkaixin", "很开心"}, {"hennanshou", "很难受"}, {"henwuyu", "很无语"}, {"henmingxian", "很明显"},
        {"henzhongyao", "很重要"}, {"henrongyi", "很容易"}, {"henxihuan", "很喜欢"}, {"henxiangxin", "很相信"},
        {"manmanlai", "慢慢来"}, {"kanbujian", "看不见"}, {"tingbudong", "听不懂"}, {"zhaobudao", "找不到"},
        {"maibudao", "买不到"}, {"chibuxia", "吃不下"}, {"fangbuxia", "放不下"}, {"zuobudao", "做不到"},
        {"xiangleban", "想了半"}, {"wanchengle", "完成了"}, {"kaishile", "开始了"}, {"jieshule", "结束了"},
        {"chumenle", "出门了"}, {"huijiale", "回家了"}, {"daojiale", "到家了"}, {"shangbanle", "上班了"},
        {"xiabanle", "下班了"}, {"shuijiaole", "睡觉了"}, {"qichuangle", "起床了"}, {"chifanle", "吃饭了"},
        {"zhendejiade", "真的假的"}, {"buhuiba", "不会吧"}, {"shibushi", "是不是"}, {"duibudui", "对不对"},
        {"haobuhao", "好不好"}, {"xingbuxing", "行不行"}, {"youmeiyou", "有没有"}, {"nengbuneng", "能不能"},
        {"yaobuyao", "要不要"}, {"keyima", "可以吗"}, {"zenmele", "怎么了"}, {"weishenme", "为什么"},
        {"shenmeshihou", "什么时候"}, {"zenmeyang", "怎么样"}, {"meiguanxi", "没关系"}, {"bukeqi", "不客气"},
        {"duibuqi", "对不起"}, {"buhaoyisi", "不好意思"}, {"xiexieni", "谢谢你"}, {"baiduyixia", "百度一下"},
        {"bangwokanyixia", "帮我看一下"}, {"mingtianzaishuo", "明天再说"}, {"wogangdaojia", "我刚到家"},
        {"youdiankadun", "有点卡顿"}, {"zhenshiwuyu", "真是无语"}, {"meibanfa", "没办法"},
        {"kanqilai", "看起来"}, {"tingqilai", "听起来"}, {"yongqilai", "用起来"}, {"zuoqilai", "做起来"},
        {"shuoqilai", "说起来"}, {"xiangqilai", "想起来"}, {"naqilai", "拿起来"}, {"zhanqilai", "站起来"},
        {"zuoxialai", "坐下来"}, {"tingxialai", "停下来"}, {"liuxialai", "留下来"}, {"jiexialai", "接下来"},
        {"houlai", "后来"}, {"yuanlai", "原来"}, {"benlai", "本来"}, {"qishi", "其实"},
        {"suiran", "虽然"}, {"danshi", "但是"}, {"yinwei", "因为"}, {"suoyi", "所以"},
        {"ruguo", "如果"}, {"erqie", "而且"}, {"bingqie", "并且"}, {"huozhe", "或者"},
        {"zhiyao", "只要"}, {"zhiyou", "只有"}, {"chufei", "除非"}, {"fouze", "否则"},
    };
    for (const auto& [py, exp] : colloquial) cases.push_back({"日常口语", "", py, exp, false});

    // 2. Context-robustness sweep: common words preceded by high-frequency contexts (must NOT be hijacked!)
    const std::vector<std::string> trap_ctxs = {"保存", "支持", "详", "仔", "可以", "已经", "我们", "但是", "没有", "需要"};
    const std::vector<std::pair<std::string, std::string>> ctx_words = {
        {"xiazai", "下载"}, {"anzhuang", "安装"}, {"shanchu", "删除"}, {"xiugai", "修改"},
        {"tianjia", "添加"}, {"chakan", "查看"}, {"sousuo", "搜索"}, {"fuzhi", "复制"},
        {"zhantie", "粘贴"}, {"shezhi", "设置"}, {"gengxin", "更新"}, {"qidong", "启动"},
        {"guanbi", "关闭"}, {"dakai", "打开"}, {"fasong", "发送"}, {"jieshou", "接收"},
        {"xianshi", "显示"}, {"yincang", "隐藏"}, {"qiehuan", "切换"}, {"shuaxin", "刷新"},
    };
    for (size_t i = 0; i < ctx_words.size(); ++i) {
        for (size_t j = 0; j < 5; ++j) {
            const std::string& ctx = trap_ctxs[(i + j) % trap_ctxs.size()];
            cases.push_back({"上文防误伤", ctx, ctx_words[i].first, ctx_words[i].second, false});
        }
    }

    // 3. Ambiguous syllable boundary & vowel-split traps
    const std::vector<std::pair<std::string, std::string>> boundary = {
        {"xiazai", "下载"}, {"fangan", "方案"}, {"fangan", "方案"}, {"xian", "先"},
        {"tianqi", "天气"}, {"jiancha", "检查"}, {"qianmian", "前面"}, {"guangzhou", "广州"},
        {"zhuangtai", "状态"}, {"shuangpin", "双拼"}, {"xianzai", "现在"}, {"xiangfa", "想法"},
        {"xiangmu", "项目"}, {"jiandan", "简单"}, {"jianyi", "建议"}, {"jiankang", "健康"},
        {"tiantian", "天天"}, {"tiaoji", "调剂"}, {"qianyue", "签约"}, {"qianzheng", "签证"},
        {"liangge", "两个"}, {"liangci", "两次"}, {"liaotian", "聊天"}, {"piaoliang", "漂亮"},
        {"xiaoxi", "消息"}, {"xiaoguo", "效果"}, {"xiaolv", "效率"}, {"diaoyan", "调研"},
        {"kuangjia", "框架"}, {"huangse", "黄色"}, {"chuangxin", "创新"}, {"chuangjian", "创建"},
        {"zhuangkuang", "状况"}, {"shuangfang", "双方"}, {"changan", "长安"}, {"pingan", "平安"},
        {"wenan", "文案"}, {"daan", "答案"}, {"baoan", "保安"}, {"zaoan", "早安"},
        {"wanan", "晚安"}, {"xinan", "西南"}, {"huainan", "淮南"}, {"henan", "河南"},
        {"hunan", "湖南"}, {"shandong", "山东"}, {"shanxi", "山西"}, {"jiangsu", "江苏"},
        {"zhejiang", "浙江"}, {"sichuan", "四川"}, {"guangdong", "广东"}, {"fujian", "福建"},
        {"liaoning", "辽宁"}, {"jilin", "吉林"}, {"hebei", "河北"}, {"anhui", "安徽"},
        {"jiangxi", "江西"}, {"hubei", "湖北"}, {"yunnan", "云南"}, {"guizhou", "贵州"},
    };
    for (const auto& [py, exp] : boundary) cases.push_back({"易劈音切分", "", py, exp, false});

    // 4. High-frequency 2-3 letter & mixed abbreviations
    const std::vector<std::pair<std::string, std::string>> abbrevs = {
        {"eq", "而且"}, {"aq", "安全"}, {"az", "安装"}, {"ap", "安排"},
        {"ej", "耳机"}, {"et", "儿童"}, {"oz", "欧洲"}, {"dd", "等等"},
        {"sm", "什么"}, {"zm", "怎么"}, {"ky", "可以"}, {"bk", "本科"},
        {"ws", "为什么"}, {"jj", "解决"}, {"xx", "谢谢"}, {"ss", "试试"},
        {"bj", "北京"}, {"gz", "广州"}, {"sz", "深圳"}, {"hz", "杭州"},
        {"nj", "南京"}, {"cd", "成都"}, {"wh", "武汉"}, {"cq", "重庆"},
        {"wx", "微信"}, {"zfb", "支付宝"}, {"wxsrf", "微信输入法"}, {"sgsrf", "搜狗输入法"},
        {"zgr", "中国人"}, {"bjdx", "北京大学"}, {"qhdx", "清华大学"}, {"rmb", "人民币"},
        {"rgzn", "人工智能"}, {"dsj", "大数据"}, {"yjs", "研究生"}, {"bgs", "办公室"},
        {"sjk", "数据库"}, {"fwq", "服务器"}, {"kfs", "开发商"}, {"cxy", "程序员"},
        {"gxy", "高血压"}, {"tnb", "糖尿病"}, {"gxb", "冠心病"}, {"xdf", "心电图"},
        {"haomk", "好命苦"}, {"zhenbc", "真不错"}, {"meikd", "没看懂"}, {"tailp", "太离谱"},
        {"woshizg", "我是中国"}, {"mingtxw", "明天下午"}, {"jinttq", "今天天气"}, {"feichhy", "非常好用"},
    };
    for (const auto& [py, exp] : abbrevs) cases.push_back({"简拼与混拼", "", py, exp, true});

    // 5. Medical, Drug, Tech & Typo recovery stress cases
    const std::vector<std::pair<std::string, std::string>> med_typo = {
        {"dixuerongliangxingxiuke", "低血容量性休克"},
        {"dixuerongliangxingxiuek", "低血容量性休克"},
        {"fenhongsepaomotan", "粉红色泡沫痰"},
        {"wuchuangzhengyatongqi", "无创正压通气"},
        {"shakubaquxieshatan", "沙库巴曲缬沙坦"},
        {"shakubaqujieshatan", "沙库巴曲缬沙坦"},
        {"guanzhuangdongmaizhouyangyinghua", "冠状动脉粥样硬化"},
        {"guanzuangdongmaizhouyangyinghua", "冠状动脉粥样硬化"},
        {"jixingfeixueshuanshuansaizheng", "急性肺血栓栓塞症"},
        {"tangniaobingtongzhengsuanzhongdu", "糖尿病酮症酸中毒"},
        {"manxingzusaixingfeijibing", "慢性阻塞性肺疾病"},
        {"xinxingguanzhuangbingdu", "新型冠状病毒"},
        {"atuofatating", "阿托伐他汀"},
        {"ruishufatating", "瑞舒伐他汀"},
        {"simeigelutai", "司美格鲁肽"},
        {"dageliejing", "达格列净"},
        {"lvbigelei", "氯吡格雷"},
        {"lvpigelei", "氯吡格雷"},
        {"pabolizhudankang", "帕博利珠单抗"},
        {"aoxitini", "奥希替尼"},
        {"wexin", "微信"}, {"dianao", "电脑"}, {"jintan", "今天"}, {"pengyu", "朋友"},
        {"sogoushurufa", "搜狗输入法"}, {"weixingshurifa", "微信输入法"},
        {"woxiangqubeijign", "我想去北京"}, {"jintiantainqi", "今天天气"},
        {"gongzuoxioalv", "工作效率"}, {"shujuku", "数据库"},
        {"xinkugongzuo", "辛苦工作"}, {"yiyuanjiancha", "医院检查"},
    };
    for (const auto& [py, exp] : med_typo) cases.push_back({"医学与纠错", "", py, exp, false});

    std::map<std::string, int> cat_total, cat_top1, cat_top3;
    std::vector<std::string> failures;
    int total = 0, top1 = 0, top3 = 0;

    for (const auto& tc : cases) {
        engine.reset();
        engine.set_context("com.stress.test", tc.ctx);
        EngineResponse resp;
        for (char c : tc.pinyin) {
            resp = engine.handle_key(KeyEvent{KeyCode::Char, 0, std::string(1, c)});
        }
        ++total;
        ++cat_total[tc.category];

        int rank = -1;
        std::string got1 = "<EMPTY>";
        if (resp.candidates && !resp.candidates->items.empty()) {
            got1 = resp.candidates->items[0].text;
            for (size_t i = 0; i < resp.candidates->items.size(); ++i) {
                if (resp.candidates->items[i].text == tc.expected) {
                    rank = static_cast<int>(i) + 1;
                    break;
                }
            }
        }
        if (rank == 1) { ++top1; ++cat_top1[tc.category]; }
        if (rank >= 1 && rank <= 3) { ++top3; ++cat_top3[tc.category]; }
        bool failed = tc.top3_ok ? (rank < 1 || rank > 3) : (rank != 1);
        if (failed) {
            std::string ctx_tag = tc.ctx.empty() ? "" : ("ctx=" + tc.ctx + " + ");
            failures.push_back("  [" + tc.category + "] " + ctx_tag + tc.pinyin + " -> #" +
                               (rank > 0 ? std::to_string(rank) : "MISS") +
                               " (top1=" + got1 + ", exp=" + tc.expected + ")");
        }
    }

    std::cout << "\n================ FlowIME Active Stress Benchmark (" << total << " cases) ================\n";
    for (const auto& [cat, cnt] : cat_total) {
        double p1 = 100.0 * cat_top1[cat] / cnt;
        double p3 = 100.0 * cat_top3[cat] / cnt;
        std::cout << "  " << cat << ": Top-1 = " << cat_top1[cat] << "/" << cnt
                  << " (" << std::fixed << std::setprecision(1) << p1 << "%), Top-3 = "
                  << cat_top3[cat] << "/" << cnt << " (" << p3 << "%)\n";
    }
    std::cout << "  --------------------------------------------------------------------------\n";
    std::cout << "  OVERALL: Top-1 = " << top1 << "/" << total << " (" << (100.0 * top1 / total)
              << "%), Top-3 = " << top3 << "/" << total << " (" << (100.0 * top3 / total) << "%)\n";
    std::cout << "============================================================================\n";
    std::cout << "Failures (" << failures.size() << "):\n";
    for (const auto& f : failures) std::cout << f << "\n";

    fs::remove_all(tmp_user, ec);
    return 0;
}
