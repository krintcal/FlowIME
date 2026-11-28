#include "flowime/aux_code.hpp"
#include <cctype>

namespace flowime {

AuxCodeTable::AuxCodeTable() {
    // Intuitive phonetic-mnemonic radical groups (natural / rime-wanxiang / xiaohe style):
    // Users remember the first letter of the radical's Chinese name:
    //   m=木/米/门/目  s=氵(水)/山/石/手(扌)/丝(纟)  h=火/禾/户  t=土/田
    //   j=钅(金)/巾    r=亻(人)/日  k=口  c=艹(草)/虫/车  y=讠(言)/月/玉/雨/衣
    //   n=女/牛  z=足/竹/子/走/辶  d=刀(刂)/大/耳(阝)  x=心(忄)/穴
    //   b=疒(病)/贝/宀  g=广/弓/革/戈  w=王/文/囗  l=力/立  f=方/风  q=犭(犬)/气
    static const std::pair<const char*, const char*> kGroups[] = {
        // m: 木 / 米 / 门 / 目
        {"m", "李梨栗林森木本末机检栓板松柏杨柳枫梅桂桃杏桥格校楼树模构框权杆村材杯极析枚枝柏柔标柱查株根核案桌棉棋棒植楚楠楷樱横橡橘橙檬檐检"},
        {"m", "米粒粉粗精糖粮糕糊糟糠门问间闻闭闲闷闹闸闺阁阅阔阐目看眉眠眼着睛睡督瞒瞧瞩"},
        // s: 氵(水) / 扌(手) / 山 / 石 / 纟(丝)
        {"s", "河海湖江汉池汤汽沈沉沙沟没沫法泛泡波泣泥注泪泰泳泽洋洗洛洞津洪活洽派流浅测济浑浓浙海涂消涉涌液涵淋淡深混清渐渡渣温港渴游渺湾湿源溜溪溶溺满漂演漫漏潜潮澄澈激灌"},
        {"s", "打扑扒扔托扛扣执扩扫扬扭扮扯扰扳扶批找承技抄把抑抓投抗折抚抛报披抬抱抵抹押抽担拆拉拌拍拐拒拓拔拖招拜拟拥拦拧拨择括拭拯拱拳拷拼拾拿持指按挑挖挨挪挫振挺挽捂捕损换捷授掉掌排探接控推掩措提插搜搞搬搭携摄摆摇摔摘摩摸撑撒撞播操擦"},
        {"s", "山岁岂岩岭岳岸峡峰岛崇崎崖崩嵌巅石矿码研砖破硬碎碗碑磁磨磷"},
        {"s", "红约纪纬纯纲纳纵纷纸纹纺纽线练组绅细织终绊经结绕绘给络绝统继绩绪续综绿维绵紧绸编缓缅纬缘缝缩缴"},
        // h: 火(灬) / 禾 / 户
        {"h", "火灭灯灰灵灶灿灼炎炒炫炮炸点炼烂烈烘烤烦烧热焦焰然煤照煮熄熔燃燕爆"},
        {"h", "禾私秋科秒秘租秤秦秩积称移稀程税稳稿穗"},
        {"h", "户房所扁扇雇"},
        // t: 土 / 田
        {"t", "土地场址均坊坍坎坐坑块坚坛坝坡坤坦坪垂型垒垢垦垫垮埃埋城域培基堂堆堕堡堤堪堰塔塘塞填境墓增墨壁坏"},
        {"t", "田由甲申电男甸界留略番畸疆"},
        // j: 钅(金) / 巾
        {"j", "金针钉钙钠钟钢钥钦钩钮钱钳钻钾铁铂铃铅铆铜铝铭铬银链销锁锅锋锌锐错锡锰锦键锻镀镇镜镰"},
        {"j", "巾币市布帅师希帐帕帖帝带席帮常帽幅幕"},
        // r: 亻(人) / 日
        {"r", "人仁什仅仆仇今介仍从仔他付仙代令以仪们仰仲件任份仿企伊伍伏休众优伙会伟传伤伦伪伯估伴伸似但位低住佐佑体何余佛作你佩佳使例供依侠侣侦侧侨侮侯侵便促俄俊俏俗俘保信俩修俯俱倍倒候倚借倡倦倩债值倾假偏做停健偶偷偿傅傍储傲傻像僧僵儒"},
        {"r", "日旦旧旨早旬旱时旺明昏易昔星映春昨昭是显晃晋晒晓晚晨普景晴晶智暂暑暖暗暮暴曙"},
        // k: 口
        {"k", "口古句另只叫召叮可台史右叶号司叹吃各合吉吊同名后吐向吓吗君吝吞吟否吧含听启吴吸吹吻吼呀呆呈告呐呕员呛呜呢周味呵呼命咀咀咆咋和咏咐咒咕咖咙咬咯咱咳咸咽哀品哄哆哇哈响哑哗哟哥哨哩哭哮哲哺哼唇唉唐唤售唯唱唾啃商啊啡啤啥啦啪喀喂善喇喉喊喘喜喝喧喻嗅嗓嗜嗦嗨嘀嘛嘴嘻器噪噬嚼囊"},
        // c: 艹(草) / 虫 / 车
        {"c", "艺艾节芋芒芙芝芦芬芭花芳芹芽苍苏苑苔苗苟若苦英范茅茄茎茶草荐荒药荷莉莎莫莱莲获莹菲萍营萧萨落著葛葡董蒋蓝蔡蔬薄薪藏藤"},
        {"c", "虫虹虽虾蚀蚁蚂蚊蚕蛋蛙蛛蛮蜂蜗蜜融螺蟹蠢"},
        {"c", "车轨轩转轮软轰轻载较辅辆辈辉辑输辖"},
        // y: 讠(言) / 月 / 玉(王) / 雨 / 衣(衤)
        {"y", "计订认讥讨让训议讯记讲讳讶许论讼讽设访诀证评诅识诈诉诊词译试诗诚话诞询详语误诱诲说诵请诸诺读课谁调谅谈谊谋谐谓谜谢谨谱"},
        {"y", "月有朋服朗望朝期肌肝肠股肥肩肺胃胆背胎胖脉脊脏脑脓脚脱脸脾腊腐腰腹腺腿膜膝膨臂"},
        {"y", "玉王玛玩环现玲珊珍珠班球理琳琴琼瑞瑜瑶璃璧"},
        {"y", "雨雪零雷雾需震霍霜霞露霸"},
        {"y", "衣补表衫衬衰袋袍袖被袭裁裂装裕裙裤裸"},
        // n: 女 / 牛
        {"n", "女奴奶奸她好如妇妈妖妙妥妨妹妻姆姐姑姓委姚姜威娃娄娇娜娟娘娱乐娶婆婉婚媒婷嫁嫌嫩"},
        {"n", "牛牡牢牧物牲特牵犀"},
        // z: 足 / 竹 / 子 / 走 / 辶
        {"z", "足趴距跟跨跪路跳践踏踢踩蹲躁跃"},
        {"z", "竹竺竿笑笔笛符第笼等筋答策简算管箭箱篇篮签籍簿"},
        {"z", "子孔孕字存孙孝孟季孤学孩"},
        {"z", "走赴赵赶起趁超越趣趋趟"},
        {"z", "边达迁迅过迈迎运近返还这进远违连迟追退送适逃逆选逊透逐递途通逛逝速造逢逻逼遇遍道遗避邀"},
        // d: 刀(刂) / 大 / 阝(耳)
        {"d", "刀刃分切刊刑划列刘则刚创初删判利别刮到制刷券刺刻剂削前剔剖剥剧剩剪副割剿劈"},
        {"d", "大太夫天央失头夸夹夺奇奈奉奋奔套奖奥"},
        {"d", "队防阳阴阵阶阻阿附际陆陈降限院除险陪陵陶陷隅隆随隐隔障"},
        // x: 心(忄) / 穴
        {"x", "心必忍志忘忙忠忧快念忽怀态怒怕怜思急性感怨怪恒恐恢恨恩恭息恰恶恼悄悉悔悟患悦悬情惊惜惠惧惨惩惯想惹愁愈愉意愚感愧慈慎慕慢慧慰懂懒"},
        {"x", "穴究穷空穿突窃窄窗窝窥"},
        // b: 疒(病) / 贝 / 宀
        {"b", "疗疙疚疟疫疤疮疯疲疼疾症病痊痒痕痘痛痢痰痴痹瘟瘦瘤癌瘫癖癫"},
        {"b", "贝贞负贡财责贤败账货质贩贪贫贬购贮贯贱贴贵贷贸费贺贼贾贿赂资赔赖赚赛赞赠赢"},
        {"b", "宁它宅宇守安宋完宏宗官宙定宛宜宝实宠审客宣室宪宫害宴宵家容宽宾宿寂寄密富寒察寡寝寞"},
        // g: 广 / 弓 / 革 / 戈
        {"g", "广庄庆床序库应底店庙府庞废度座庭康庸廉廊廓"},
        {"g", "弓引弘弛弟张弥弦弧弯弱弹强"},
        {"g", "革靴靶鞋鞍"},
        {"g", "戈戏成我戒或战截戴"},
        // w: 文 / 囗 / 禾
        {"w", "文刘齐斋斑"},
        {"w", "囚四回因团园困围固国图圆圈"},
        // l: 力 / 立
        {"l", "力办功加务劣动助努劫励劲劳势勇勉勒勘勤"},
        {"l", "立站章竟童端竭"},
        // f: 方 / 风
        {"f", "方施旁旅旋族旗"},
        {"f", "风凤飘飙"},
        // q: 犭(犬) / 气
        {"q", "犯状狂狄狐狗狠独狮狱狼猎猛猜猪猫猴献"},
        {"q", "气氛氟氢氧氨氮氯氰"},
    };

    char_to_codes_.reserve(2500);
    for (const auto& [code, chars] : kGroups) {
        std::string_view sv(chars);
        for (size_t i = 0; i < sv.size(); ) {
            unsigned char c = static_cast<unsigned char>(sv[i]);
            size_t len = 1;
            if ((c & 0xE0) == 0xC0) len = 2;
            else if ((c & 0xF0) == 0xE0) len = 3;
            else if ((c & 0xF8) == 0xF0) len = 4;
            if (i + len > sv.size()) break;
            std::string ch(sv.substr(i, len));
            auto& existing = char_to_codes_[ch];
            if (existing.find(code[0]) == std::string::npos) {
                existing.push_back(code[0]);
            }
            i += len;
        }
    }
}

std::string AuxCodeTable::first_utf8_char(std::string_view s) {
    if (s.empty()) return "";
    unsigned char c = static_cast<unsigned char>(s[0]);
    size_t len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    return std::string(s.substr(0, std::min(len, s.size())));
}

std::string AuxCodeTable::last_utf8_char(std::string_view s) {
    if (s.empty()) return "";
    size_t i = s.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) --i;
    return std::string(s.substr(i));
}

bool AuxCodeTable::matches_aux(std::string_view word, std::string_view aux_prefix) const {
    if (word.empty() || aux_prefix.empty()) return false;
    char target = static_cast<char>(std::tolower(static_cast<unsigned char>(aux_prefix[0])));

    auto check_char = [&](const std::string& ch) -> bool {
        auto it = char_to_codes_.find(ch);
        return it != char_to_codes_.end() && it->second.find(target) != std::string::npos;
    };

    std::string first = first_utf8_char(word);
    if (aux_prefix.size() == 1) {
        if (check_char(first)) return true;
        std::string last = last_utf8_char(word);
        if (last != first && check_char(last)) return true;
        return false;
    }

    // Two-letter aux code: first char matches aux[0], last char matches aux[1]
    char target2 = static_cast<char>(std::tolower(static_cast<unsigned char>(aux_prefix[1])));
    std::string last = last_utf8_char(word);
    auto it1 = char_to_codes_.find(first);
    auto it2 = char_to_codes_.find(last);
    return it1 != char_to_codes_.end() && it1->second.find(target) != std::string::npos &&
           it2 != char_to_codes_.end() && it2->second.find(target2) != std::string::npos;
}

std::string AuxCodeTable::describe_code(std::string_view aux_prefix) const {
    if (aux_prefix.empty()) return "偏旁形码";
    char c = static_cast<char>(std::tolower(static_cast<unsigned char>(aux_prefix[0])));
    switch (c) {
        case 'm': return "木/米/门/目";
        case 's': return "氵水/扌手/山/石/纟";
        case 'h': return "火/禾/户";
        case 't': return "土/田";
        case 'j': return "钅金/巾";
        case 'r': return "亻人/日";
        case 'k': return "口";
        case 'c': return "艹草/虫/车";
        case 'y': return "讠言/月/玉/雨/衣";
        case 'n': return "女/牛";
        case 'z': return "足/竹/子/走/辶";
        case 'd': return "刀/大/阝耳";
        case 'x': return "心/忄/穴";
        case 'b': return "疒病/贝/宀";
        case 'g': return "广/弓/革/戈";
        case 'w': return "王/文/囗";
        case 'l': return "力/立";
        case 'f': return "方/风";
        case 'q': return "犭犬/气";
        default: return "偏旁形码";
    }
}

} // namespace flowime
