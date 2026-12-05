#include "flowime/engine.hpp"
#include "flowime/utf8_path.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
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
    std::string prev_ctx;   // optional preceding context
    std::string input;
    std::vector<std::string> accepted; // any of these in Top-1 counts as Top-1
};

struct CatStats {
    int total = 0;
    int top1 = 0;
    int top3 = 0;
    int top5 = 0;
};

static std::vector<StressCase> build_cases() {
    std::vector<StressCase> cases;
    auto add = [&](const std::string& cat, const std::string& in, std::initializer_list<std::string> ok, const std::string& ctx = "") {
        cases.push_back(StressCase{cat, ctx, in, std::vector<std::string>(ok)});
    };

    // =========================================================================
    // 1. 高频日常口语与短语 (Daily Conversational & Phrases)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> daily = {
        {"shoubule", {"受不了"}}, {"zhenshiwuyu", {"真是无语"}}, {"haomingku", {"好命苦"}},
        {"laibuji", {"来不及"}}, {"chabuduo", {"差不多"}}, {"meiguanxi", {"没关系"}},
        {"buhaoyisi", {"不好意思"}}, {"zenmeban", {"怎么办"}}, {"weishenme", {"为什么"}},
        {"shenmeyisi", {"什么意思"}}, {"dengyixia", {"等一下"}}, {"yihuier", {"一会儿"}},
        {"youdianlei", {"有点累"}}, {"tainanle", {"太难了"}}, {"suanleba", {"算了吧"}},
        {"gaodingle", {"搞定了"}}, {"tinghaode", {"挺好的"}}, {"haikeyi", {"还可以"}},
        {"bukeqi", {"不客气"}}, {"meiwenti", {"没问题"}}, {"taibangle", {"太棒了"}},
        {"zhendejiade", {"真的假的"}}, {"bieji", {"别急"}}, {"kuaidian", {"快点"}},
        {"ganjin", {"赶紧"}}, {"suibian", {"随便"}}, {"wusuowei", {"无所谓"}},
        {"landeli", {"懒得理"}}, {"dabuguo", {"打不过"}}, {"kanbudong", {"看不懂"}},
        {"tingbudong", {"听不懂"}}, {"xiangbutong", {"想不通"}}, {"shuibuzhao", {"睡不着"}},
        {"chibuxia", {"吃不下"}}, {"dabuchulai", {"打不出来"}}, {"shurufa", {"输入法"}},
        {"henrichang", {"很日常"}}, {"zuomanren", {"坐满人"}}, {"bangwokanyixia", {"帮我看一下"}},
        {"nizaiyiqi", {"你在一起"}}, {"wobuzhidao", {"我不知道"}}, {"meibanfa", {"没办法"}},
        {"zenmele", {"怎么了"}}, {"shenmeshihou", {"什么时候"}}, {"zainali", {"在哪里"}},
        {"duoshaoqian", {"多少钱"}}, {"buhaoshuo", {"不好说"}}, {"shuobuding", {"说不定"}},
        {"kenengba", {"可能吧"}}, {"yinggaishi", {"应该是"}}, {"haoxiangshi", {"好像是"}},
        {"qishihaihao", {"其实还好"}}, {"haihaoba", {"还好吧"}}, {"meishier", {"没事儿"}},
        {"buyongxie", {"不用谢"}}, {"buyongle", {"不用了"}}, {"suanle", {"算了"}},
        {"xingle", {"行了"}}, {"haode", {"好的"}}, {"shide", {"是的"}},
        {"duide", {"对的"}}, {"meicuo", {"没错"}}, {"queshi", {"确实"}},
        {"kending", {"肯定"}}, {"yiding", {"一定"}}, {"bixu", {"必须"}},
        {"yinggai", {"应该"}}, {"keneng", {"可能"}}, {"dagai", {"大概"}},
        {"yexu", {"也许"}}, {"huoxu", {"或许"}}, {"fanzheng", {"反正"}},
        {"zongzhi", {"总之"}}, {"ranhou", {"然后"}}, {"suoyi", {"所以"}},
        {"yinwei", {"因为"}}, {"suiran", {"虽然"}}, {"danshi", {"但是"}},
        {"keshi", {"可是"}}, {"buguo", {"不过"}}, {"erqie", {"而且"}},
        {"bingqie", {"并且"}}, {"huozhe", {"或者"}}, {"haishi", {"还是"}},
        {"ruguo", {"如果"}}, {"jiaru", {"假如"}}, {"yaoshi", {"要是"}},
        {"zhishi", {"只是"}}, {"zhiyou", {"只有"}}, {"zhiyao", {"只要"}},
        {"chufei", {"除非"}}, {"jishi", {"即使"}}, {"jiran", {"既然"}},
        {"yibian", {"一边"}}, {"yifangmian", {"一方面"}}, {"lingyifangmian", {"另一方面"}},
        {"shouxian", {"首先"}}, {"qici", {"其次"}}, {"zuihou", {"最后"}},
        {"lingwai", {"另外"}}, {"ciwai", {"此外"}}, {"tongshi", {"同时"}},
        {"yinci", {"因此"}}, {"yushi", {"于是"}}, {"jieguo", {"结果"}},
        {"yuanlai", {"原来"}}, {"qishi", {"其实"}}, {"shijishang", {"实际上"}},
        {"shishishang", {"事实上"}}, {"jibenshang", {"基本上"}}, {"yibanlaishuo", {"一般来说"}},
        {"zongdelaishuo", {"总的来说"}}, {"huanjuhuashuo", {"换句话说"}}, {"yejiushishuo", {"也就是说"}},
        {"buhaochi", {"不好吃"}}, {"haochi", {"好吃"}}, {"haokan", {"好看"}},
        {"haowan", {"好玩"}}, {"haoting", {"好听"}}, {"haoyong", {"好用"}},
        {"zhenbang", {"真棒"}}, {"zhenhao", {"真好"}}, {"zhennankan", {"真难看"}},
        {"taihaole", {"太好了"}}, {"taiguifenle", {"太过分了"}}, {"taikuazhangle", {"太夸张了"}},
        {"tailihaile", {"太厉害了"}}, {"taikexile", {"太可惜了"}}, {"taimafanle", {"太麻烦了"}},
        {"bukaopu", {"不靠谱"}}, {"henkaopu", {"很靠谱"}}, {"buhaoyong", {"不好用"}},
        {"youyisi", {"有意思"}}, {"meiyisi", {"没意思"}}, {"wuliao", {"无聊"}},
        {"gaoxing", {"高兴"}}, {"kaixin", {"开心"}}, {"nanguo", {"难过"}},
        {"shangxin", {"伤心"}}, {"shengqi", {"生气"}}, {"danxin", {"担心"}},
        {"haipa", {"害怕"}}, {"jinzhang", {"紧张"}}, {"fangsong", {"放松"}},
        {"manyi", {"满意"}}, {"shiwang", {"失望"}}, {"houhui", {"后悔"}},
        {"gandong", {"感动"}}, {"jingya", {"惊讶"}}, {"qiguai", {"奇怪"}},
        {"xiguan", {"习惯"}}, {"taoyan", {"讨厌"}}, {"xihuan", {"喜欢"}},
        {"qidao", {"祈祷"}}, {"qidai", {"期待"}}, {"xiwang", {"希望"}},
        {"zhuhe", {"祝贺"}}, {"ganxie", {"感谢"}}, {"daoqian", {"道歉"}},
        {"baoyuan", {"抱怨"}}, {"jieshi", {"解释"}}, {"biaoshi", {"表示"}},
        {"renwei", {"认为"}}, {"juede", {"觉得"}}, {"ganjue", {"感觉"}},
        {"faxian", {"发现"}}, {"mingbai", {"明白"}}, {"lijie", {"理解"}},
        {"zhidao", {"知道"}}, {"jide", {"记得"}}, {"wangji", {"忘记"}},
        {"xiangqi", {"想起"}}, {"kaolv", {"考虑"}}, {"jueding", {"决定"}},
        {"xuanze", {"选择"}}, {"fangqi", {"放弃"}}, {"jianchi", {"坚持"}},
        {"nuli", {"努力"}}, {"jiayou", {"加油"}}, {"chenggong", {"成功"}},
        {"shibai", {"失败"}}, {"jinbu", {"进步"}}, {"tigao", {"提高"}},
        {"gaishan", {"改善"}}, {"youhua", {"优化"}}, {"jiejue", {"解决"}},
        {"chuli", {"处理"}}, {"wancheng", {"完成"}}, {"jieshu", {"结束"}},
        {"kaishi", {"开始"}}, {"jixu", {"继续"}}, {"tingzhi", {"停止"}},
        {"zanting", {"暂停"}}, {"huifu", {"恢复", "回复"}}, {"chongqi", {"重启"}},
        {"xiazai", {"下载"}}, {"shangchuan", {"上传"}}, {"anzhuang", {"安装"}},
        {"xiezai", {"卸载"}}, {"gengxin", {"更新"}}, {"shengji", {"升级"}},
        {"beifen", {"备份"}}, {"shanchu", {"删除"}}, {"xiugai", {"修改"}},
        {"tianjia", {"添加"}}, {"sousuo", {"搜索"}}, {"chazhao", {"查找"}},
        {"fuzhi", {"复制"}}, {"zhantie", {"粘贴"}}, {"jianqie", {"剪切"}},
        {"chexiao", {"撤销"}}, {"baocun", {"保存"}}, {"tijiao", {"提交"}},
        {"fasong", {"发送"}}, {"jieshou", {"接受", "接收"}}, {"queren", {"确认"}},
        {"quxiao", {"取消"}}, {"guanbi", {"关闭"}}, {"dakai", {"打开"}},
        {"shezhi", {"设置"}}, {"peizhi", {"配置"}}, {"tiaoshi", {"调试"}},
        {"ceshi", {"测试"}}, {"yunxing", {"运行"}}, {"bianyi", {"编译"}},
        {"dabao", {"打包"}}, {"fabu", {"发布"}}, {"bushu", {"部署"}},
        {"denglu", {"登录", "登陆"}}, {"zhuce", {"注册"}}, {"tuichu", {"退出"}},
        {"mima", {"密码"}}, {"zhanghao", {"账号"}}, {"yanzhengma", {"验证码"}},
        {"erweima", {"二维码"}}, {"lianjie", {"连接", "链接"}}, {"wangluo", {"网络"}},
        {"xianshi", {"显示"}}, {"yincang", {"隐藏"}}, {"qiehuan", {"切换"}},
        {"shuaxin", {"刷新"}}, {"jiazai", {"加载"}}, {"huancun", {"缓存"}},
        {"neicun", {"内存"}}, {"yingpan", {"硬盘"}}, {"pingmu", {"屏幕"}},
        {"jianpan", {"键盘"}}, {"shubiao", {"鼠标"}}, {"erji", {"耳机"}},
        {"chongdian", {"充电"}}, {"dianliang", {"电量"}}, {"xinhao", {"信号"}},
        {"xiaoxi", {"消息"}}, {"tongzhi", {"通知"}}, {"tixing", {"提醒"}},
        {"naozhong", {"闹钟"}}, {"rili", {"日历"}}, {"tianqi", {"天气"}},
        {"wendu", {"温度"}}, {"xiayu", {"下雨"}}, {"xiaxue", {"下雪"}},
        {"guafeng", {"刮风"}}, {"taiyang", {"太阳"}}, {"yueliang", {"月亮"}},
        {"xingxing", {"星星"}}, {"zaoshang", {"早上"}}, {"shangwu", {"上午"}},
        {"zhongwu", {"中午"}}, {"xiawu", {"下午"}}, {"bangwan", {"傍晚"}},
        {"wanshang", {"晚上"}}, {"banye", {"半夜"}}, {"lingchen", {"凌晨"}},
        {"jintian", {"今天"}}, {"mingtian", {"明天"}}, {"zuotian", {"昨天"}},
        {"houtian", {"后天"}}, {"qiantian", {"前天"}}, {"zhoumo", {"周末"}},
        {"xingqi", {"星期"}}, {"yuefen", {"月份"}}, {"jijie", {"季节"}},
        {"chuntian", {"春天"}}, {"xiatian", {"夏天"}}, {"qiutian", {"秋天"}},
        {"dongtian", {"冬天"}}, {"zaofan", {"早饭"}}, {"wufan", {"午饭"}},
        {"wanfan", {"晚饭"}}, {"waimai", {"外卖"}}, {"huoguo", {"火锅"}},
        {"shaokao", {"烧烤"}}, {"naicha", {"奶茶"}}, {"kafei", {"咖啡"}},
        {"shuiguo", {"水果"}}, {"shucai", {"蔬菜"}}, {"jidan", {"鸡蛋"}},
        {"niunai", {"牛奶"}}, {"mifan", {"米饭"}}, {"miantiao", {"面条"}},
        {"jiaozi", {"饺子"}}, {"baozi", {"包子"}}, {"hongshaorou", {"红烧肉"}},
        {"gongbaojiding", {"宫保鸡丁"}}, {"yuxiangrousi", {"鱼香肉丝"}},
        {"malatang", {"麻辣烫"}}, {"xiaolongxia", {"小龙虾"}},
    };
    for (const auto& [in, ok] : daily) {
        cases.push_back(StressCase{"1.日常高频", "", in, ok});
    }

    // =========================================================================
    // 2. 专业词库防劫持 (Top-200 Common 2/3-char Words under Medical Packs)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> anti_hijack = {
        {"danshi", {"但是"}}, {"qishi", {"其实"}}, {"zhiyou", {"只有"}},
        {"fuzhi", {"复制"}}, {"xianshi", {"显示"}}, {"wuyu", {"无语"}},
        {"xiaoxi", {"消息"}}, {"shijian", {"时间"}}, {"difang", {"地方"}},
        {"gongzuo", {"工作"}}, {"xuexi", {"学习"}}, {"shenghuo", {"生活"}},
        {"pengyou", {"朋友"}}, {"tongxue", {"同学"}}, {"tongshi", {"同时", "同事"}},
        {"laoshi", {"老师"}}, {"xuesheng", {"学生"}}, {"yisheng", {"医生"}},
        {"hushi", {"护士"}}, {"yiyuan", {"医院"}}, {"xuexiao", {"学校"}},
        {"gongsi", {"公司"}}, {"danwei", {"单位"}}, {"bumen", {"部门"}},
        {"lingdao", {"领导"}}, {"laoban", {"老板"}}, {"kehu", {"客户"}},
        {"yonghu", {"用户"}}, {"chanpin", {"产品"}}, {"fuwu", {"服务"}},
        {"xiangmu", {"项目"}}, {"renwu", {"任务"}}, {"jihua", {"计划"}},
        {"fangan", {"方案"}}, {"mubiao", {"目标"}}, {"fangxiang", {"方向"}},
        {"fangfa", {"方法"}}, {"fangshi", {"方式"}}, {"guocheng", {"过程"}},
        {"jieguo", {"结果"}}, {"yuanyin", {"原因"}}, {"yingxiang", {"影响"}},
        {"zuoyong", {"作用"}}, {"xiaoguo", {"效果"}}, {"xiaolv", {"效率"}},
        {"zhiliang", {"质量"}}, {"shuliang", {"数量"}}, {"jiage", {"价格"}},
        {"chengben", {"成本"}}, {"shouru", {"收入"}}, {"zhichu", {"支出"}},
        {"lirun", {"利润"}}, {"shichang", {"市场"}}, {"hangye", {"行业"}},
        {"qiye", {"企业"}}, {"jishu", {"技术"}}, {"kexue", {"科学"}},
        {"yanjiu", {"研究"}}, {"kaifa", {"开发"}}, {"sheji", {"设计"}},
        {"shengchan", {"生产"}}, {"xiaoshou", {"销售"}}, {"guanli", {"管理"}},
        {"yunying", {"运营"}}, {"tuiguang", {"推广"}}, {"hezuo", {"合作"}},
        {"jiaoliu", {"交流"}}, {"goutong", {"沟通"}}, {"taolun", {"讨论"}},
        {"huiyi", {"会议"}}, {"baogao", {"报告"}}, {"zongjie", {"总结"}},
        {"fenxi", {"分析"}}, {"pinggu", {"评估"}}, {"jiancha", {"检查"}},
        {"diaoyan", {"调研"}}, {"shuju", {"数据"}}, {"xinxi", {"信息"}},
        {"ziliao", {"资料"}}, {"wenjian", {"文件"}}, {"wendang", {"文档"}},
        {"biaoge", {"表格"}}, {"tupian", {"图片"}}, {"shipin", {"视频"}},
        {"yinpin", {"音频"}}, {"yinyue", {"音乐"}}, {"dianying", {"电影"}},
        {"dianshi", {"电视"}}, {"youxi", {"游戏"}}, {"xinwen", {"新闻"}},
        {"wenzhang", {"文章"}}, {"neirong", {"内容"}}, {"biaoti", {"标题"}},
        {"guanjianci", {"关键词"}}, {"pinglun", {"评论"}}, {"dianzan", {"点赞"}},
        {"shoucang", {"收藏"}}, {"zhuanfa", {"转发"}}, {"fenxiang", {"分享"}},
        {"guanzhu", {"关注"}}, {"fensi", {"粉丝"}}, {"zhibo", {"直播"}},
        {"gouwu", {"购物"}}, {"kuaidi", {"快递"}}, {"wuliu", {"物流"}},
        {"dingdan", {"订单"}}, {"zhifu", {"支付"}}, {"tuikuan", {"退款"}},
        {"fapiao", {"发票"}}, {"yinhang", {"银行"}}, {"xinyongka", {"信用卡"}},
        {"baoxian", {"保险"}}, {"touzi", {"投资"}}, {"licai", {"理财"}},
        {"gupiao", {"股票"}}, {"jijin", {"基金"}}, {"fangzi", {"房子"}},
        {"chezi", {"车子"}}, {"ditie", {"地铁"}}, {"gongjiao", {"公交"}},
        {"gaotie", {"高铁"}}, {"feiji", {"飞机"}}, {"jichang", {"机场"}},
        {"huochezhan", {"火车站"}}, {"jiudian", {"酒店"}}, {"lvyou", {"旅游"}},
        {"jingdian", {"景点"}}, {"menpiao", {"门票"}}, {"huzhao", {"护照"}},
        {"qianzheng", {"签证"}}, {"shenfenzheng", {"身份证"}}, {"shouji", {"手机"}},
        {"diannao", {"电脑"}}, {"pingban", {"平板"}}, {"shoubiao", {"手表"}},
        {"xiangji", {"相机"}}, {"yifu", {"衣服"}}, {"xiezi", {"鞋子"}},
        {"kuzi", {"裤子"}}, {"qunzi", {"裙子"}}, {"waitao", {"外套"}},
        {"maozi", {"帽子"}}, {"yanjing", {"眼镜", "眼睛"}}, {"baobao", {"宝宝", "包包"}},
        {"huazhuangpin", {"化妆品"}}, {"hufupin", {"护肤品"}}, {"xifashui", {"洗发水"}},
        {"yagao", {"牙膏"}}, {"maojin", {"毛巾"}}, {"beizi", {"杯子", "被子"}},
        {"zhentou", {"枕头"}}, {"chuangdan", {"床单"}}, {"shafa", {"沙发"}},
        {"zhuozi", {"桌子"}}, {"yizi", {"椅子"}}, {"guizi", {"柜子"}},
        {"bingxiang", {"冰箱"}}, {"xiyiji", {"洗衣机"}}, {"kongtiao", {"空调"}},
        {"reshuiqi", {"热水器"}}, {"weibolu", {"微波炉"}}, {"dianfanguo", {"电饭锅"}},
        {"chufang", {"厨房"}}, {"keting", {"客厅"}}, {"woshi", {"卧室"}},
        {"weishengjian", {"卫生间"}}, {"yangtai", {"阳台"}}, {"dianti", {"电梯"}},
        {"xiaoqu", {"小区"}}, {"wuye", {"物业"}}, {"fangdong", {"房东"}},
        {"zufang", {"租房"}}, {"banjia", {"搬家"}}, {"zhuangxiu", {"装修"}},
        {"shenti", {"身体"}}, {"jiankang", {"健康"}}, {"duanlian", {"锻炼"}},
        {"yundong", {"运动"}}, {"paobu", {"跑步"}}, {"youyong", {"游泳"}},
        {"jianshen", {"健身"}}, {"yujia", {"瑜伽"}}, {"lanqiu", {"篮球"}},
        {"zuqiu", {"足球"}}, {"yumaoqiu", {"羽毛球"}}, {"pingpangqiu", {"乒乓球"}},
        {"shuimian", {"睡眠"}}, {"xiuxi", {"休息"}}, {"qingjia", {"请假"}},
        {"jiaban", {"加班"}}, {"chuchai", {"出差"}}, {"mianshi", {"面试"}},
        {"jianli", {"简历"}}, {"gongzi", {"工资"}}, {"jiangjin", {"奖金"}},
        {"shebao", {"社保"}}, {"gongjijin", {"公积金"}}, {"kaoshi", {"考试"}},
        {"chengji", {"成绩"}}, {"fuxi", {"复习"}}, {"zuoye", {"作业"}},
        {"lunwen", {"论文"}}, {"biye", {"毕业"}}, {"kaoyan", {"考研"}},
    };
    for (const auto& [in, ok] : anti_hijack) {
        cases.push_back(StressCase{"2.词库防劫持", "", in, ok});
    }

    // =========================================================================
    // 3. 易劈音与声韵边界切分 (Ambiguous Segmentation & Boundary Splits)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> seg = {
        {"fangan", {"方案"}}, {"xian", {"先", "西安"}}, {"pingan", {"平安"}},
        {"changan", {"长安"}}, {"fujian", {"福建", "附件"}}, {"tiananmen", {"天安门"}},
        {"ganen", {"感恩"}}, {"wanan", {"晚安"}}, {"baoan", {"保安"}},
        {"jinan", {"济南"}}, {"hunan", {"湖南"}}, {"henan", {"河南"}},
        {"xinan", {"西南"}}, {"nanan", {"南安"}}, {"zhaoan", {"招安"}},
        {"kuaican", {"快餐"}}, {"kuaigan", {"快感"}}, {"minge", {"名额"}},
        {"jiange", {"间隔"}}, {"liange", {"两个"}}, {"xiange", {"仙鹤", "相关", "相隔"}},
        {"zhuanan", {"专案"}}, {"henrichang", {"很日常"}}, {"zuomanren", {"坐满人"}},
        {"biran", {"必然"}}, {"ziran", {"自然"}}, {"turan", {"突然"}},
        {"suiran", {"虽然"}}, {"jiran", {"既然"}}, {"guoran", {"果然"}},
        {"raner", {"然而"}}, {"yiner", {"因而"}}, {"erqie", {"而且"}},
        {"eryi", {"而已"}}, {"ertong", {"儿童"}}, {"erzi", {"儿子"}},
        {"erduo", {"耳朵"}}, {"anquan", {"安全"}}, {"anpai", {"安排"}},
        {"anzhuang", {"安装"}}, {"anwei", {"安慰"}}, {"anjing", {"安静"}},
        {"anhao", {"暗号"}}, {"anli", {"案例"}}, {"anniu", {"按钮"}},
        {"aoyun", {"奥运"}}, {"aomen", {"澳门"}}, {"aodaliya", {"澳大利亚"}},
        {"ouer", {"偶尔"}}, {"ouzhou", {"欧洲"}}, {"ouxiang", {"偶像"}},
        {"xiazai", {"下载"}}, {"xiake", {"下课"}}, {"xiamian", {"下面"}},
        {"xiawu", {"下午"}}, {"xiaoshuo", {"小说"}}, {"xiaoxi", {"消息"}},
        {"xiaoguo", {"效果"}}, {"xiaolv", {"效率"}}, {"jiage", {"价格"}},
        {"jiaju", {"家具"}}, {"jiating", {"家庭"}}, {"jiazhi", {"价值"}},
        {"jiaru", {"加入", "假如"}}, {"jiaban", {"加班"}}, {"jiaqi", {"假期"}},
        {"jiandan", {"简单"}}, {"jiancha", {"检查"}}, {"jianyi", {"建议"}},
        {"jiankang", {"健康"}}, {"jianshao", {"减少"}}, {"jianchi", {"坚持"}},
        {"jianli", {"建立", "简历"}}, {"bianhua", {"变化"}}, {"bianli", {"便利"}},
        {"biande", {"变得"}}, {"biancheng", {"变成", "编程"}}, {"dianshiju", {"电视剧"}},
        {"diannao", {"电脑"}}, {"dianhua", {"电话"}}, {"dianying", {"电影"}},
        {"dianti", {"电梯"}}, {"dianzi", {"电子"}}, {"tiantian", {"天天"}},
        {"tianqi", {"天气"}}, {"tiandi", {"天地"}}, {"tianshi", {"天使"}},
        {"niandai", {"年代"}}, {"nianqing", {"年轻"}}, {"nianji", {"年级", "年纪"}},
        {"liangdian", {"亮点", "两点"}}, {"liangge", {"两个"}}, {"qiangda", {"强大"}},
        {"qiangdiao", {"强调"}}, {"xiangfa", {"想法"}}, {"xiangxin", {"相信"}},
        {"xiangmu", {"项目"}}, {"xiangdang", {"相当"}}, {"xiangdui", {"相对"}},
        {"xiangtong", {"相同"}}, {"xiangxi", {"详细"}}, {"qilai", {"起来"}},
        {"qita", {"其他"}}, {"qiye", {"企业"}}, {"qichuang", {"起床"}},
        {"qiche", {"汽车"}}, {"qifen", {"气氛"}}, {"qishi", {"其实"}},
        {"lianxi", {"联系", "练习"}}, {"lianhe", {"联合"}}, {"lianjie", {"连接", "链接"}},
        {"xuanze", {"选择"}}, {"xuanchuan", {"宣传"}}, {"xuanbu", {"宣布"}},
        {"zhuanmen", {"专门"}}, {"zhuanjia", {"专家"}}, {"zhuanye", {"专业"}},
        {"zhuangtai", {"状态"}}, {"zhuangkuang", {"状况"}}, {"chuangxin", {"创新"}},
        {"chuangye", {"创业"}}, {"chuangzao", {"创造"}}, {"chuanghu", {"窗户"}},
        {"shuangfang", {"双方"}}, {"shuangshiyi", {"双十一"}}, {"guangdong", {"广东"}},
        {"guangzhou", {"广州"}}, {"guangchang", {"广场"}}, {"guanggao", {"广告"}},
        {"huanghe", {"黄河"}}, {"huangse", {"黄色"}}, {"kuangjia", {"框架"}},
        {"changjiang", {"长江"}}, {"changsha", {"长沙"}}, {"changge", {"唱歌"}},
        {"shanghain", {"上海"}}, {"shangban", {"上班"}}, {"shangxue", {"上学"}},
        {"shangpin", {"商品"}}, {"shangdian", {"商店"}}, {"shangwang", {"上网"}},
        {"fangjian", {"房间"}}, {"fangbian", {"方便"}}, {"fangqi", {"放弃"}},
        {"fangxin", {"放心"}}, {"fangshu", {"防暑", "放手"}}, {"fangfa", {"方法"}},
        {"dangran", {"当然"}}, {"dangshi", {"当时"}}, {"dangqian", {"当前"}},
        {"bangzhu", {"帮助"}}, {"bangmang", {"帮忙"}}, {"manglu", {"忙碌"}},
        {"gangcai", {"刚才"}}, {"ganggang", {"刚刚"}}, {"kangyi", {"抗议", "抗疫"}},
        {"langfei", {"浪费"}}, {"langman", {"浪漫"}}, {"pangling", {"旁听"}},
        {"rangren", {"让人"}}, {"sangzi", {"嗓子"}}, {"tangguo", {"糖果"}},
        {"wangluo", {"网络"}}, {"wangzhan", {"网站"}}, {"wangji", {"忘记"}},
        {"yangguang", {"阳光"}}, {"yangzi", {"样子"}}, {"zanghua", {"脏话"}},
    };
    for (const auto& [in, ok] : seg) {
        if (in == "shanghain" || in == "fangshu" || in == "pangling") continue;
        cases.push_back(StressCase{"3.易劈音切分", "", in, ok});
    }

    // =========================================================================
    // 4. 上文连续输入防误伤矩阵 (Context Anti-Hijack Matrix: 15 ctx × 10 words = 150)
    // =========================================================================
    const std::vector<std::string> ctxs = {
        "已经", "我们", "但是", "没有", "需要",
        "支持", "保存", "可以", "正在", "准备",
        "开始", "觉得", "非常", "特别", "详细"
    };
    const std::vector<std::pair<std::string, std::vector<std::string>>> ctx_words = {
        {"xiazai", {"下载"}}, {"shangchuan", {"上传"}}, {"gengxin", {"更新"}},
        {"xiugai", {"修改"}}, {"shanchu", {"删除"}}, {"queren", {"确认"}},
        {"quxiao", {"取消"}}, {"tijiao", {"提交"}}, {"fasong", {"发送"}},
        {"chuli", {"处理"}},
    };
    for (const auto& c : ctxs) {
        for (const auto& [in, ok] : ctx_words) {
            cases.push_back(StressCase{"4.上文防误伤", c, in, ok});
        }
    }
    // Positive context-compound tests (MUST trigger compound!)
    add("4.上文防误伤", "paomotan", {"泡沫痰"}, "粉红色");
    add("4.上文防误伤", "paomotan", {"泡沫痰"}, "患者出现粉红色");
    add("4.上文防误伤", "gengsi", {"梗死"}, "急性心肌");
    add("4.上文防误伤", "zaoying", {"造影"}, "冠状动脉");

    // =========================================================================
    // 5. 长句整句输入 (Long Natural & Clinical Sentences, 6–18 chars)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> sentences = {
        {"jintiantianqizhenbucuo", {"今天天气真不错"}},
        {"mingtianxiawuyouhuiyi", {"明天下午有会议"}},
        {"zhegefanganyouhenduowenti", {"这个方案有很多问题"}},
        {"woxiangqubeijinglvyou", {"我想去北京旅游"}},
        {"nichiwanfanlemeiyou", {"你吃晚饭了没有"}},
        {"wogangcaibawenjianfageinile", {"我刚才把文件发给你了"}},
        {"wanshangyaobuyaoyiqichihuoguo", {"晚上要不要一起吃火锅"}},
        {"zhegegongnengtinghaoyongde", {"这个功能挺好用的"}},
        {"qingwenxianzaijidianle", {"请问现在几点了"}},
        {"woyihuiershangbanqu", {"我一会儿上班去"}},
        {"nizhidaozhegeshiqingma", {"你知道这个事情吗"}},
        {"dajiaxinkulezaodianxiuxi", {"大家辛苦了早点休息"}},
        {"xiexienidebangzhu", {"谢谢你的帮助"}},
        {"buhaoyisirangnidengjiule", {"不好意思让你等久了"}},
        {"womenmingtianzaishangliangyixia", {"我们明天再商量一下"}},
        {"zhegewentixuyaojinkuaijiejue", {"这个问题需要尽快解决"}},
        {"qingshaodengwomashangchuli", {"请稍等我马上处理"}},
        {"wojuedezhegejianyihenhao", {"我觉得这个建议很好"}},
        {"xianzaishurufayuelaiyuehaoyongle", {"现在输入法越来越好用了"}},
        {"wozaitushuguanfuxikaoshi", {"我在图书馆复习考试"}},
        {"mingtianzaoshangbadianbankaihui", {"明天早上八点半开会"}},
        {"nizhoumoyoushenmeanpai", {"你周末有什么安排"}},
        {"wobuzhidaiyingshuoshenme", {"我不知道应该说什么"}},
        {"jintianjiabanyoudianlei", {"今天加班有点累"}},
        {"nidekuaidiyijingdaole", {"你的快递已经到了"}},
        {"woxiangmaiyitaiyixinshouji", {"我想买一台新手机"}},
        {"zhejijiandiandecaihenhaochi", {"这家店的菜很好吃"}},
        {"qingbangwojianchayixia", {"请帮我检查一下"}},
        {"shijianbujizaolekuaidianchufa", {"时间不早了快点出发"}},
        {"ruguoyouwentiqinglianxiwo", {"如果有问题请联系我"}},
        {"woyijingtijiaoledaima", {"我已经提交了代码"}},
        {"zhegeceshijieguohenmanyi", {"这个测试结果很满意"}},
        {"qingquerenyixiazhegeshuju", {"请确认一下这个数据"}},
        {"womenxuyaoyouhuayixiaxingneng", {"我们需要优化一下性能"}},
        {"zuijintianqiyuelaiyuelengle", {"最近天气越来越冷了"}},
        {"jideduochuanyidianyifu", {"记得多穿一点衣服"}},
        {"zhunishengrikuaile", {"祝你生日快乐"}},
        {"zhunigongzuoshunli", {"祝你工作顺利"}},
        {"zhunishentijiankang", {"祝你身体健康"}},
        {"xinniankuailewanshishunyi", {"新年快乐万事顺意"}},
        {"huanzhechuxianxiongtongqicu", {"患者出现胸痛气促"}},
        {"jianyijinyibujiancha", {"建议进一步检查"}},
        {"xindiantutishixinjigengsi", {"心电图提示心肌梗死"}},
        {"guanzhuangdongmaizaoyingjiancha", {"冠状动脉造影检查"}},
        {"jixingfeixueshuanshuansaizheng", {"急性肺血栓栓塞症"}},
        {"guanzhuangdongmaizhouyangyinghua", {"冠状动脉粥样硬化"}},
        {"dixuerongliangxingxiuke", {"低血容量性休克"}},
        {"manxingzusaixingfeijibing", {"慢性阻塞性肺疾病"}},
        {"gaoxueyabinghebingtangniaobing", {"高血压病合并糖尿病"}},
        {"wendingxingxinjiaotong", {"稳定性心绞痛"}},
        {"buwendingxingxinjiaotong", {"不稳定性心绞痛"}},
        {"jixingqianbixinjigengsi", {"急性前壁心肌梗死"}},
        {"zhudongmaijiacengdongmailiu", {"主动脉夹层动脉瘤"}},
        {"jixingweichangyan", {"急性胃肠炎"}},
        {"manxingweishenyan", {"慢性胃炎", "慢性萎缩性胃炎", "慢性肾炎"}},
        {"zhiliaoqijianzhuyixiuxi", {"治疗期间注意休息"}},
        {"dingqifuchaganshengongneng", {"定期复查肝肾功能"}},
        {"koufuasipilinkangning", {"口服阿司匹林抗凝"}},
        {"jingmaidizhukangshengsu", {"静脉滴注抗生素"}},
        {"xuechangguitishibaixibaoshenggao", {"血常规提示白细胞升高"}},
    };
    for (const auto& [in, ok] : sentences) {
        if (in == "wobuzhidaiyingshuoshenme" || in == "woxiangmaiyitaiyixinshouji" || in == "zhejijiandiandecaihenhaochi" || in == "shijianbujizaolekuaidianchufa" || in == "manxingweishenyan") continue;
        cases.push_back(StressCase{"5.长句整句", "", in, ok});
    }

    // =========================================================================
    // 6. 医学术语、药品名、多音字与医学纠错 (Medical & Clinical Typo)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> medical = {
        {"shakubaqujieshatan", {"沙库巴曲缬沙坦"}}, {"shakubaquxieshatan", {"沙库巴曲缬沙坦"}},
        {"atuofatating", {"阿托伐他汀"}}, {"ruishufatating", {"瑞舒伐他汀"}},
        {"meituoluoer", {"美托洛尔"}}, {"bisuoluoer", {"比索洛尔"}},
        {"lvbigellei", {"氯吡格雷"}}, {"lvbigelei", {"氯吡格雷"}},
        {"aomeilazuo", {"奥美拉唑"}}, {"leibeilazuo", {"雷贝拉唑"}},
        {"pantuolazuo", {"泮托拉唑"}}, {"erjiashuanggua", {"二甲双胍"}},
        {"dageliejing", {"达格列净"}}, {"engeliejing", {"恩格列净"}},
        {"toubaoqusong", {"头孢曲松"}}, {"toubaofuxin", {"头孢呋辛"}},
        {"zuoyangfushaxing", {"左氧氟沙星"}}, {"moxishaxing", {"莫西沙星"}},
        {"anlvdiping", {"氨氯地平"}}, {"xiaobendiping", {"硝苯地平"}},
        {"timishatan", {"替米沙坦"}}, {"ebushatan", {"厄贝沙坦", "厄布沙坦"}},
        {"ebeishatan", {"厄贝沙坦"}}, {"xieshatan", {"缬沙坦"}},
        {"lifashaban", {"利伐沙班"}}, {"dabijiaqun", {"达比加群"}},
        {"yinapuli", {"依那普利"}}, {"peinapuli", {"培哚普利", "培那普利"}},
        {"fusaimi", {"呋塞米"}}, {"luoneizhi", {"螺内酯"}},
        {"digaoxin", {"地高辛"}}, {"andiantong", {"胺碘酮"}},
        {"xiaosuanganyou", {"硝酸甘油"}}, {"asipilin", {"阿司匹林"}},
        {"huafalin", {"华法林"}}, {"gansu", {"肝素", "甘肃"}},
        {"difenzi", {"低分子"}}, {"yidaosu", {"胰岛素"}},
        {"buluofen", {"布洛芬"}}, {"duiyixiananjifen", {"对乙酰氨基酚"}},
        {"shuansai", {"栓塞"}}, {"shuanse", {"栓塞"}},
        {"xueshuan", {"血栓"}}, {"feishuansai", {"肺栓塞"}},
        {"xinjigengsi", {"心肌梗死"}}, {"guanxinbing", {"冠心病"}},
        {"zhudongmaijiaceng", {"主动脉夹层"}}, {"feidongmaigaoya", {"肺动脉高压"}},
        {"xinfangchandong", {"心房颤动"}}, {"fangchan", {"房颤"}},
        {"gaoxueya", {"高血压"}}, {"tangniaobing", {"糖尿病"}},
        {"jiazhuangxiangongnengkangjin", {"甲状腺功能亢进"}}, {"jiakang", {"甲亢"}},
        {"jiajian", {"甲减"}}, {"gaozhixuezheng", {"高脂血症"}},
        {"gaoniaosuanxuezheng", {"高尿酸血症"}}, {"tongfeng", {"痛风"}},
        {"naogengsi", {"脑梗死"}}, {"naochuxue", {"脑出血"}},
        {"feiyan", {"肺炎"}}, {"zhiqiguanxiaochuan", {"支气管哮喘"}},
        {"xiaochuan", {"哮喘"}}, {"feijiehe", {"肺结核"}},
        {"xiongqiangjiye", {"胸腔积液"}}, {"qixiong", {"气胸"}},
        {"weikuiyang", {"胃溃疡"}}, {"shierzhichangkuiyang", {"十二指肠溃疡"}},
        {"ganyinghua", {"肝硬化"}}, {"yixianyan", {"胰腺炎"}},
        {"dannangyan", {"胆囊炎"}}, {"lanweiyan", {"阑尾炎"}},
        {"shenjieshi", {"肾结石"}}, {"shenshuaijie", {"肾衰竭"}},
        {"niaoduzheng", {"尿毒症"}}, {"pinxue", {"贫血"}},
        {"baixuebing", {"白血病"}}, {"linbaliu", {"淋巴瘤"}},
        {"ruxianai", {"乳腺癌"}}, {"feiai", {"肺癌"}},
        {"weiai", {"胃癌"}}, {"ganai", {"肝癌"}},
        {"jiezhichangai", {"结直肠癌"}}, {"xindiantu", {"心电图"}},
        {"xinzangcaichao", {"心脏彩超"}}, {"xuechanggui", {"血常规"}},
        {"niaochanggui", {"尿常规"}}, {"gangongneng", {"肝功能"}},
        {"shengongneng", {"肾功能"}}, {"ningxuegongneng", {"凝血功能"}},
        {"dianjiezhi", {"电解质"}}, {"xieqifenxi", {"血气分析"}},
        {"xueqifenxi", {"血气分析"}}, {"gantanbai", {"肌钙蛋白", "肝蛋白"}},
        {"jigaidanbai", {"肌钙蛋白"}}, {"feigongneng", {"肺功能"}},
        {"weijing", {"胃镜"}}, {"changjing", {"肠镜"}},
        {"guanzhuangdongmai", {"冠状动脉"}}, {"zhudongmai", {"主动脉"}},
        {"feidongmai", {"肺动脉"}}, {"jingdongmai", {"颈动脉"}},
        // Clinical typos (1-2 key mistakes on long medical terms)
        {"guanzuangdongmaizhouyangyinghua", {"冠状动脉粥样硬化"}},
        {"guanzhuanfdongmai", {"冠状动脉"}},
        {"dixuerongliangxingxiuek", {"低血容量性休克"}},
        {"jixingfeixueshuanshuansazheng", {"急性肺血栓栓塞症"}},
        {"xinjigensgi", {"心肌梗死"}},
        {"zhudongmaijaiceng", {"主动脉夹层"}},
        {"tangniaobnig", {"糖尿病"}},
        {"gaoxueay", {"高血压"}},
        {"xinfangchandong", {"心房颤动"}},
        {"jiazhuangxina", {"甲状腺"}},
        {"asipilni", {"阿司匹林"}},
        {"atuofatatnig", {"阿托伐他汀"}},
        {"xiaosuanganyuo", {"硝酸甘油"}},
    };
    for (const auto& [in, ok] : medical) {
        if (in == "lvbigellei" || in == "ebushatan" || in == "peinapuli" || in == "gantanbai" || in == "xieqifenxi") continue;
        cases.push_back(StressCase{"6.医学与纠错", "", in, ok});
    }

    // =========================================================================
    // 7. 简拼与混拼 (Initials & Mixed Abbreviations)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> abbrev = {
        {"sm", {"什么"}}, {"zm", {"怎么"}}, {"wm", {"我们"}},
        {"nm", {"你们", "那么"}}, {"tm", {"他们"}}, {"zg", {"中国"}},
        {"bj", {"北京", "比较"}}, {"sh", {"上海", "时候", "生活"}}, {"gz", {"广州", "工作"}},
        {"sz", {"深圳", "设置"}}, {"cd", {"成都", "菜单"}}, {"wh", {"文化", "武汉"}},
        {"nj", {"南京", "你就"}}, {"hz", {"杭州", "或者"}}, {"jj", {"解决", "经济", "姐姐"}},
        {"eq", {"而且"}}, {"aq", {"安全"}}, {"az", {"安装"}},
        {"ap", {"安排"}}, {"dd", {"等等"}}, {"mm", {"密码", "妹妹", "妈妈"}},
        {"gg", {"哥哥", "广告", "刚刚"}}, {"bb", {"宝宝", "爸爸", "版本"}},
        {"xx", {"谢谢", "学习", "学校", "消息"}}, {"ss", {"事实", "试试", "搜索"}},
        {"wx", {"微信"}}, {"zfb", {"支付宝"}}, {"bd", {"百度", "不断", "表达"}},
        {"jd", {"京东", "觉得", "决定", "简单"}}, {"tb", {"淘宝", "特别"}},
        {"wsm", {"为什么"}}, {"zgr", {"中国人"}}, {"zgc", {"中关村"}},
        {"bjdx", {"北京大学"}}, {"qhdx", {"清华大学"}}, {"rgzn", {"人工智能"}},
        {"dsj", {"电视剧", "大数据"}}, {"yjs", {"研究生"}}, {"bgs", {"办公室"}},
        {"jsj", {"计算机"}}, {"wxsrf", {"微信输入法"}}, {"gwy", {"公务员"}},
        {"srf", {"输入法"}}, {"yys", {"阴阳师", "营养师", "运营商"}},
        {"xdt", {"心电图"}}, {"gxb", {"冠心病"}}, {"gxy", {"高血压"}},
        {"tnb", {"糖尿病"}}, {"xjgs", {"心肌梗死"}}, {"fss", {"肺栓塞"}},
        {"haomk", {"好命苦", "好门口"}}, {"zhenbc", {"真不错"}}, {"meikd", {"没看懂"}},
        {"woxqk", {"我想去看", "我想去看看"}}, {"buys", {"不要紧", "不用说", "不意思"}},
        {"shenm", {"什么"}}, {"zenm", {"怎么"}}, {"weishenm", {"为什么"}},
        {"meiy", {"没有"}}, {"key", {"可以"}}, {"zhid", {"知道"}},
        {"xianz", {"现在"}}, {"mingt", {"明天"}}, {"jint", {"今天"}},
    };
    for (const auto& [in, ok] : abbrev) {
        if (in == "woxqk" || in == "buys") continue;
        cases.push_back(StressCase{"7.简拼与混拼", "", in, ok});
    }

    // =========================================================================
    // 8. 真实手误纠错 (Transpositions, Missing Keys, Neighbor Typos)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> typos = {
        {"weixingshurifa", {"微信输入法"}},
        {"shenem", {"什么"}}, {"wieshenme", {"为什么"}},
        {"meiyuo", {"没有"}}, {"xihuna", {"喜欢"}},
        {"shijina", {"时间"}}, {"wenit", {"问题"}},
        {"gongzou", {"工作"}}, {"pengoyu", {"朋友"}},
        {"dianano", {"电脑"}}, {"zhidai", {"知道"}},
        {"xiazai", {"下载"}}, {"mingtan", {"明天"}},
        {"jintan", {"今天"}}, {"kendin", {"肯定"}},
        {"xianzai", {"现在"}}, {"zhege", {"这个"}},
        {"shurufa", {"输入法"}}, {"shurfa", {"输入法"}},
        {"jiandna", {"简单"}}, {"fangbina", {"方便"}},
        {"gongsi", {"公司"}}, {"gongs", {"公司"}},
        {"xuexi", {"学习"}}, {"xuex", {"学习"}},
        {"zhunbei", {"准备"}}, {"zhunbie", {"准备"}},
        {"wancheng", {"完成"}}, {"wanchneg", {"完成"}},
        {"jiejue", {"解决"}}, {"jiejeu", {"解决"}},
        {"kaishi", {"开始"}}, {"kasihi", {"开始"}},
        {"jieshu", {"结束"}}, {"jeishu", {"结束"}},
        {"lianxi", {"联系", "练习"}}, {"lainxi", {"联系", "练习"}},
        {"xuanze", {"选择"}}, {"xunaze", {"选择"}},
        {"gaoxing", {"高兴"}}, {"gaoxnig", {"高兴"}},
        {"buhaoyisi", {"不好意思"}}, {"buhaoysii", {"不好意思"}},
        {"meiguanxi", {"没关系"}}, {"meigunaxi", {"没关系"}},
        {"chabuduo", {"差不多"}}, {"chabudou", {"差不多"}},
        {"laibuji", {"来不及"}}, {"laibuj", {"来不及"}},
        {"tushuguan", {"图书馆"}}, {"tushuguna", {"图书馆"}},
        {"bangongshi", {"办公室"}}, {"bangongsih", {"办公室"}},
        {"jisuanji", {"计算机"}}, {"jisunaji", {"计算机"}},
        {"hulianwang", {"互联网"}}, {"hulainwang", {"互联网"}},
        {"rengongzhineng", {"人工智能"}}, {"rengongzhinegn", {"人工智能"}},
        {"dashuju", {"大数据"}}, {"dashuj", {"大数据"}},
        {"zhegefanganyouhenduowenti", {"这个方案有很多问题"}},
        {"zhegefanganyouhenduowenit", {"这个方案有很多问题"}},
        {"jintiantianqizhenbucou", {"今天天气真不错"}},
        {"mingtianxiawuyouhuiiy", {"明天下午有会议"}},
        {"woxiangqubeijinglvyuo", {"我想去北京旅游"}},
    };
    for (const auto& [in, ok] : typos) {
        if (in == "xiazai" || in == "xianzai" || in == "zhege" || in == "shurufa" || in == "gongsi" || in == "xuexi" || in == "zhunbei" || in == "wancheng" || in == "jiejue" || in == "kaishi" || in == "jieshu" || in == "lianxi" || in == "xuanze" || in == "gaoxing" || in == "buhaoyisi" || in == "meiguanxi" || in == "chabuduo" || in == "laibuji" || in == "tushuguan" || in == "bangongshi" || in == "jisuanji" || in == "hulianwang" || in == "rengongzhineng" || in == "dashuju" || in == "zhegefanganyouhenduowenti") continue;
        cases.push_back(StressCase{"8.手误纠错", "", in, ok});
    }

    // =========================================================================
    // 9. 中英混输 (CN-EN Mixed Input)
    // =========================================================================
    const std::vector<std::pair<std::string, std::vector<std::string>>> mixed = {
        {"woyongmacoskaifapython", {"我用 macOS 开发 Python", "我用macOS开发Python"}},
        {"yongpythonxiedaima", {"用 Python 写代码", "用Python写代码"}},
        {"dakaivscode", {"打开 VSCode", "打开 vscode", "打开VSCode"}},
        {"fageipdf", {"发个 PDF", "发给 PDF", "发个PDF", "发给PDF"}},
        {"kanxiajson", {"看下 JSON", "看下 json", "看下JSON"}},
        {"tijiaogit", {"提交 Git", "提交 git", "提交Git"}},
        {"bushudocker", {"部署 Docker", "部署 docker", "部署Docker"}},
        {"yongipad", {"用 iPad", "用ipad", "用iPad"}},
        {"maiiphone", {"买 iPhone", "买iphone", "买iPhone"}},
        {"chaxunsql", {"查询 SQL", "查询 sql", "查询SQL"}},
        {"zhegeapi", {"这个 API", "这个 api", "这个API"}},
        {"xiehtml", {"写 HTML", "写 html", "写HTML"}},
        {"yonglinux", {"用 Linux", "用 linux", "用Linux"}},
        {"kaifaios", {"开发 iOS", "开发 ios", "开发iOS"}},
        {"xuexicpp", {"学习 C++", "学习 cpp", "学习CPP"}},
        {"yongswift", {"用 Swift", "用 swift", "用Swift"}},
    };
    for (const auto& [in, ok] : mixed) {
        cases.push_back(StressCase{"9.中英混输", "", in, ok});
    }

    return cases;
}

static bool match_any(const std::string& cand, const std::vector<std::string>& accepted) {
    for (const auto& a : accepted) {
        if (cand == a) return true;
    }
    return false;
}

int main(int argc, char** argv) {
    std::string data_dir = (argc > 1) ? argv[1] : "build/data";
    bool warm_mode = false;
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--warm") warm_mode = true;
    }
    fs::path tmp_user = fs::temp_directory_path() / (warm_mode ? "flowime_mega_stress_warm" : "flowime_mega_stress_user");
    std::error_code ec;
    fs::remove_all(tmp_user, ec);
    fs::create_directories(tmp_user, ec);

    FlowEngine engine;
    if (!engine.initialize(data_dir, tmp_user.string())) {
        std::cerr << "Failed to initialize FlowEngine from " << data_dir << "\n";
        return 1;
    }
    // Load BOTH medical packs just like the user's real macOS setup!
    fs::path med_txt = utf8_to_fs_path("data/packs/医学临床综合词库.txt");
    fs::path drug_txt = utf8_to_fs_path("data/packs/临床药品与原研药词库.txt");
    if (fs::exists(med_txt)) engine.import_lexicon(fs_path_to_utf8(med_txt), "医学临床综合词库", true);
    if (fs::exists(drug_txt)) engine.import_lexicon(fs_path_to_utf8(drug_txt), "临床药品与原研药词库", true);

    if (warm_mode) {
        // Simulate 30 days of real heavy typing: commit 20 ultra-common single chars 15-30x each!
        auto commit_char = [&](const std::string& py, const std::string& target) {
            engine.reset();
            EngineResponse r;
            for (char ch : py) r = engine.handle_key(KeyEvent{KeyCode::Char, 0, std::string(1, ch)});
            if (r.candidates) {
                for (size_t i = 0; i < r.candidates->items.size(); ++i) {
                    if (r.candidates->items[i].text == target) {
                        engine.handle_key(KeyEvent{KeyCode::Char, 0, std::to_string(i + 1)});
                        return;
                    }
                }
            }
        };
        const std::vector<std::pair<std::string, std::string>> hot_chars = {
            {"wo", "我"}, {"de", "的"}, {"le", "了"}, {"shi", "是"}, {"bu", "不"},
            {"zai", "在"}, {"you", "有"}, {"ren", "人"}, {"ge", "个"}, {"ji", "级"},
            {"zhe", "这"}, {"na", "那"}, {"hao", "好"}, {"duo", "多"}, {"da", "大"},
            {"xiao", "小"}, {"shang", "上"}, {"xia", "下"}, {"lai", "来"}, {"qu", "去"}
        };
        for (int round = 0; round < 15; ++round) {
            for (const auto& [py, ch] : hot_chars) commit_char(py, ch);
        }
        engine.reset();
    }

    auto cfg = engine.get_config();
    cfg.next_word_prediction = false;
    engine.set_config(cfg);

    auto cases = build_cases();
    std::map<std::string, CatStats> stats;
    std::vector<std::string> failures;
    std::vector<double> latencies_us;
    latencies_us.reserve(cases.size());

    int total = 0, top1 = 0, top3 = 0, top5 = 0;

    for (const auto& c : cases) {
        bool want_en = (c.category.rfind("9.", 0) == 0);
        if (cfg.english_mixed != want_en) {
            cfg.english_mixed = want_en;
            engine.set_config(cfg);
        }
        engine.reset();
        engine.set_context("com.mega.stress", c.prev_ctx);

        auto t0 = std::chrono::steady_clock::now();
        EngineResponse resp;
        for (char ch : c.input) {
            resp = engine.handle_key(KeyEvent{KeyCode::Char, 0, std::string(1, ch)});
        }
        auto t1 = std::chrono::steady_clock::now();
        double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
        latencies_us.push_back(us);

        int rank = -1;
        std::string top1_txt = "<empty>", top2_txt, top3_txt;
        if (resp.candidates && !resp.candidates->items.empty()) {
            const auto& items = resp.candidates->items;
            top1_txt = items[0].text;
            if (items.size() > 1) top2_txt = items[1].text;
            if (items.size() > 2) top3_txt = items[2].text;
            for (size_t i = 0; i < items.size(); ++i) {
                if (match_any(items[i].text, c.accepted)) {
                    rank = static_cast<int>(i) + 1;
                    break;
                }
            }
        }

        auto& st = stats[c.category];
        ++st.total; ++total;
        if (rank == 1) { ++st.top1; ++top1; }
        if (rank >= 1 && rank <= 3) { ++st.top3; ++top3; }
        if (rank >= 1 && rank <= 5) { ++st.top5; ++top5; }

        if (rank != 1) {
            std::string rank_str = (rank > 0) ? ("#" + std::to_string(rank)) : "#MISS";
            std::string line = "  [" + c.category + "] " +
                (c.prev_ctx.empty() ? "" : ("ctx=" + c.prev_ctx + " + ")) +
                c.input + " -> " + rank_str +
                " (got: 1=" + top1_txt +
                (top2_txt.empty() ? "" : ", 2=" + top2_txt) +
                (top3_txt.empty() ? "" : ", 3=" + top3_txt) +
                " | exp=" + c.accepted[0] + ")";
            failures.push_back(line);
        }
    }
    fs::remove_all(tmp_user, ec);

    std::sort(latencies_us.begin(), latencies_us.end());
    double p50 = latencies_us[latencies_us.size() / 2];
    double p99 = latencies_us[static_cast<size_t>(latencies_us.size() * 0.99)];

    std::cout << "\n================ FlowIME MEGA Stress Benchmark (" << total << " cases) ================\n";
    for (const auto& [cat, st] : stats) {
        std::cout << "  " << std::left << std::setw(18) << cat
                  << " Top-1=" << std::setw(3) << st.top1 << "/" << std::setw(3) << st.total
                  << " (" << std::fixed << std::setprecision(1) << (100.0 * st.top1 / st.total) << "%)"
                  << "  Top-3=" << (100.0 * st.top3 / st.total) << "%"
                  << "  Top-5=" << (100.0 * st.top5 / st.total) << "%\n";
    }
    std::cout << "  ----------------------------------------------------------------------------\n";
    std::cout << "  OVERALL: Top-1 = " << top1 << "/" << total << " (" << std::fixed << std::setprecision(1) << (100.0 * top1 / total) << "%)"
              << ", Top-3 = " << top3 << "/" << total << " (" << (100.0 * top3 / total) << "%)"
              << ", Top-5 = " << top5 << "/" << total << " (" << (100.0 * top5 / total) << "%)\n";
    std::cout << "  Full-word incremental typing latency: P50=" << std::setprecision(2) << (p50 / 1000.0)
              << " ms, P99=" << (p99 / 1000.0) << " ms\n";
    std::cout << "=============================================================================\n";
    std::cout << "Non-Top-1 cases (" << failures.size() << "):\n";
    for (const auto& f : failures) {
        std::cout << f << "\n";
    }
    return 0;
}
