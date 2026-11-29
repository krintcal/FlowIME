#!/usr/bin/env python3
"""
Build FlowIME ready-to-import Chinese Medical & Clinical Drug lexicon packs:
  1. data/packs/医学临床综合词库.txt   (THUOCL 18.7k medical corpus + clinical terms & colloquial readings)
  2. data/packs/临床药品与原研药词库.txt (NMPA yuanyanyao + lvwzhen imported drugs + modern clinical formulary)
"""
import json
import os
import re
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXT_MED = ROOT / "data" / "external" / "medical"
OUT_DIR = ROOT / "data" / "packs"
OUT_DIR.mkdir(parents=True, exist_ok=True)

CJK_RE = re.compile(r"^[\u4e00-\u9fff]{2,12}$")
FORMULATION_SUFFIXES = (
    "肠溶缓释胶囊", "肠溶缓释片", "口服混悬液", "干混悬剂", "分散片", "咀嚼片", "口崩片",
    "肠溶胶囊", "缓释胶囊", "控释胶囊", "软胶囊", "硬胶囊", "肠溶片", "缓释片", "控释片",
    "薄膜衣片", "糖衣片", "滴眼液", "眼用凝胶", "鼻喷雾剂", "气雾剂", "吸入粉雾剂", "吸入气雾剂",
    "吸入用混悬液", "雾化吸入用溶液", "注射用浓溶液", "注射用冻干粉", "注射液", "氯化钠注射液",
    "葡萄糖注射液", "预充式注射液", "口服溶液", "口服液", "混悬液", "颗粒剂", "颗粒", "散剂",
    "乳膏剂", "乳膏", "软膏剂", "软膏", "凝胶剂", "凝胶", "贴剂", "透皮贴剂", "栓剂", "滴剂",
    "胶囊剂", "胶囊", "片剂", "片", "注射用", "粉针剂", "冻干粉针", "洗剂", "搽剂", "喷雾剂",
    "溶液剂", "合剂", "糖浆剂", "糖浆", "滴丸", "丸剂", "浓缩丸", "水丸", "蜜丸",
)

# High-frequency clinical terms & colloquial alternate readings (word, optional_pinyin)
CURATED_CLINICAL = [
    # 血栓 / 呼吸 / 危重症 (including colloquial sai/xie readings)
    ("栓塞", "shuan se"), ("栓塞", "shuan sai"),
    ("肺栓塞", "fei shuan se"), ("肺栓塞", "fei shuan sai"),
    ("肺血栓栓塞症", "fei xue shuan shuan se zheng"), ("肺血栓栓塞症", "fei xue shuan shuan sai zheng"),
    ("急性肺血栓栓塞症", "ji xing fei xue shuan shuan se zheng"), ("急性肺血栓栓塞症", "ji xing fei xue shuan shuan sai zheng"),
    ("急性肺栓塞", "ji xing fei shuan se"), ("急性肺栓塞", "ji xing fei shuan sai"),
    ("肺动脉栓塞", "fei dong mai shuan se"), ("肺动脉栓塞", "fei dong mai shuan sai"),
    ("肺动脉造影", None), ("CT肺动脉造影", None), ("核素肺通气灌注显像", None),
    ("下肢深静脉超声", None), ("加压静脉超声", None), ("深静脉血栓", None), ("深静脉血栓形成", None),
    ("下肢深静脉血栓", None), ("静脉血栓栓塞症", "jing mai xue shuan shuan se zheng"),
    ("静脉血栓栓塞症", "jing mai xue shuan shuan sai zheng"),
    ("血栓", "xue shuan"), ("血栓", "xie shuan"), ("栓子", None), ("血栓形成", None),
    ("脑栓塞", "nao shuan se"), ("脑栓塞", "nao shuan sai"),
    ("心肌梗塞", "xin ji geng se"), ("心肌梗塞", "xin ji geng sai"),
    ("急性心肌梗死", None), ("心肌梗死", None), ("脑梗塞", "nao geng se"), ("脑梗塞", "nao geng sai"),
    ("急性脑梗死", None), ("动脉栓塞", "dong mai shuan se"), ("动脉栓塞", "dong mai shuan sai"),
    ("空气栓塞", "kong qi shuan se"), ("脂肪栓塞", "zhi fang shuan se"), ("羊水栓塞", "yang shui shuan se"),
    ("获得性危险因素", None), ("遗传性危险因素", None), ("易栓症", None), ("高凝状态", None),
    ("抗磷脂综合征", None), ("长期卧床", None), ("制动", None), ("恶性肿瘤", None), ("围手术期", None),
    ("口服避孕药", None), ("激素替代治疗", None), ("中心静脉置管", None), ("下腔静脉滤器", None),
    ("抗凝治疗", None), ("溶栓治疗", None), ("系统性溶栓", None), ("导管定向溶栓", None),
    ("血气分析", None), ("动脉血气分析", None), ("低氧血症", None), ("低碳酸血症", None),
    ("呼吸性碱中毒", None), ("呼吸性酸中毒", None), ("代谢性酸中毒", None), ("代谢性碱中毒", None),
    ("肺泡动脉血氧分压差", None), ("呼吸困难", None), ("胸膜性胸痛", None), ("咯血", None),
    ("晕厥", None), ("三联征", None), ("颈静脉怒张", None), ("右心功能不全", None), ("右心室扩大", None),
    ("肺动脉高压", None), ("肺源性心脏病", None), ("慢性阻塞性肺疾病", None), ("支气管哮喘", None),
    ("社区获得性肺炎", None), ("医院获得性肺炎", None), ("呼吸机相关性肺炎", None), ("间质性肺疾病", None),
    ("特发性肺纤维化", None), ("急性呼吸窘迫综合征", None), ("气胸", None), ("张力性气胸", None),
    ("胸腔积液", None), ("肺不张", None), ("支气管扩张", None), ("肺结核", None), ("肺癌", None),
    # 心衰 / 肺水肿 / 休克 / 呼吸支持（急诊与 ICU 高频长词）
    ("粉红色泡沫痰", None), ("泡沫痰", None), ("急性肺水肿", None), ("肺水肿", None),
    ("急性左心衰竭", None), ("急性左心衰", None), ("急性右心衰竭", None), ("慢性心力衰竭", None),
    ("端坐呼吸", None), ("夜间阵发性呼吸困难", None), ("劳力性呼吸困难", None), ("心源性呼吸困难", None),
    ("心源性病因", None), ("非心源性病因", None), ("首要治疗目标", None),
    ("低血容量性休克", None), ("低血容量休克", None), ("低血容量", None),
    ("心源性休克", None), ("分布性休克", None), ("梗阻性休克", None),
    ("感染性休克", None), ("过敏性休克", None), ("失血性休克", None), ("神经源性休克", None),
    ("休克早期", None), ("休克代偿期", None), ("休克失代偿期", None), ("难治性休克", None),
    ("有效循环血量", None), ("液体复苏", None), ("补液扩容", None), ("血管活性药物", None),
    ("中心静脉压", None), ("平均动脉压", None), ("乳酸清除率", None), ("毛细血管再充盈时间", None),
    ("正压通气", None), ("无创正压通气", None), ("有创正压通气", None),
    ("正压通氧", None), ("无创正压通氧", None), ("无创呼吸机", None), ("有创呼吸机", None),
    ("持续气道正压通气", None), ("双水平气道正压通气", None), ("呼气末正压", None),
    ("高流量氧疗", None), ("经鼻高流量氧疗", None), ("高流量鼻导管氧疗", None),
    ("面罩吸氧", None), ("储氧面罩", None), ("鼻导管吸氧", None), ("机械通气", None),
    ("氧合指数", None), ("血氧饱和度", None), ("指脉氧", None), ("潮气量", None), ("气道峰压", None),
    ("咯血", "ka xue"), ("咯血", "ge xue"), ("咯血", "ka xie"),
    ("荨麻疹", "xun ma zhen"), ("荨麻疹", "qian ma zhen"),
    ("沙库巴曲缬沙坦", "sha ku ba qu xie sha tan"), ("沙库巴曲缬沙坦", "sha ku ba qu jie sha tan"),
    ("缬沙坦", "xie sha tan"), ("缬沙坦", "jie sha tan"),
    # 心血管
    ("冠状动脉粥样硬化性心脏病", None), ("冠心病", None), ("急性冠脉综合征", None), ("不稳定型心绞痛", None),
    ("稳定型心绞痛", None), ("心房颤动", None), ("心房扑动", None), ("室性心动过速", None),
    ("心室颤动", None), ("阵发性室上性心动过速", None), ("房室传导阻滞", None), ("病态窦房结综合征", None),
    ("心力衰竭", None), ("左心衰竭", None), ("右心衰竭", None), ("射血分数降低型心衰", None),
    ("射血分数保留型心衰", None), ("高血压危象", None), ("高血压急症", None), ("主动脉夹层", None),
    ("感染性心内膜炎", None), ("病毒性心肌炎", None), ("扩张型心肌病", None), ("肥厚型心肌病", None),
    ("心包积液", None), ("心脏压塞", None), ("二尖瓣狭窄", None), ("二尖瓣关闭不全", None),
    ("主动脉瓣狭窄", None), ("主动脉瓣关闭不全", None), ("经皮冠状动脉介入治疗", None),
    ("冠状动脉旁路移植术", None), ("心脏彩超", None), ("超声心动图", None), ("心电图", None),
    ("肌钙蛋白", None), ("脑钠肽", None), ("心肌酶谱", None), ("血脂四项", None),
    # 消化 / 肝胆 / 肾内 / 内分泌 / 血液 / 神经 / 风湿
    ("消化性溃疡", None), ("十二指肠溃疡", None), ("胃食管反流病", None), ("上消化道出血", None),
    ("食管胃底静脉曲张破裂出血", None), ("肝硬化", None), ("失代偿期肝硬化", None), ("肝性脑病", None),
    ("自发性细菌性腹膜炎", None), ("肝肾综合征", None), ("急性胰腺炎", None), ("重症急性胰腺炎", None),
    ("胆囊结石", None), ("急性胆囊炎", None), ("急性梗阻性化脓性胆管炎", None), ("炎症性肠病", None),
    ("溃疡性结肠炎", None), ("克罗恩病", None), ("肠梗阻", None), ("急性阑尾炎", None),
    ("急性肾损伤", None), ("慢性肾脏病", None), ("肾病综合征", None), ("急性肾小球肾炎", None),
    ("尿路感染", None), ("肾盂肾炎", None), ("尿毒症", None), ("血液透析", None), ("腹膜透析", None),
    ("糖尿病酮症酸中毒", None), ("高渗性高血糖状态", None), ("低血糖昏迷", None), ("甲状腺功能亢进症", None),
    ("甲状腺功能减退症", None), ("甲状腺危象", None), ("库欣综合征", None), ("原发性醛固酮增多症", None),
    ("嗜铬细胞瘤", None), ("痛风性关节炎", None), ("高尿酸血症", None), ("骨质疏松症", None),
    ("缺铁性贫血", None), ("巨幼细胞贫血", None), ("再生障碍性贫血", None), ("溶血性贫血", None),
    ("急性髓系白血病", None), ("急性淋巴细胞白血病", None), ("慢性粒细胞白血病", None),
    ("多发性骨髓瘤", None), ("弥散性血管内凝血", None), ("原发免疫性血小板减少症", None),
    ("系统性红斑狼疮", None), ("类风湿关节炎", None), ("强直性脊柱炎", None), ("干燥综合征", None),
    ("蛛网膜下腔出血", None), ("脑出血", None), ("短暂性脑缺血发作", None), ("癫痫持续状态", None),
    ("帕金森病", None), ("阿尔茨海默病", None), ("重症肌无力", None), ("吉兰巴雷综合征", None),
    ("化脓性脑膜炎", None), ("病毒性脑炎", None), ("脓毒症", None), ("脓毒性休克", None),
    ("多器官功能障碍综合征", None), ("弥漫性血管内凝血", None), ("休克指数", None),
    ("凝血功能", None), ("凝血酶原时间", None), ("活化部分凝血活酶时间", None), ("纤维蛋白原", None),
    ("国际标准化比值", None), ("二聚体", None), ("降钙素原", None), ("反应蛋白", None),
    ("血常规", None), ("尿常规", None), ("便常规", None), ("肝功能", None), ("肾功能", None),
    ("电解质", None), ("肿瘤标志物", None), ("骨髓穿刺", None), ("腰椎穿刺", None), ("胸腔穿刺", None),
    ("腹腔穿刺", None), ("气管插管", None), ("无创通气", None), ("有创机械通气", None),
    ("心肺复苏", None), ("电除颤", None), ("鉴别诊断", None), ("诊疗计划", None), ("主诉", None),
    ("现病史", None), ("既往史", None), ("个人史", None), ("家族史", None), ("体格检查", None),
    ("辅助检查", None), ("初步诊断", None), ("查体", None), ("叩诊", None), ("听诊", None), ("触诊", None),
    ("视诊", None), ("湿啰音", None), ("干啰音", None), ("哮鸣音", None), ("病理征", None),
    ("脑膜刺激征", None), ("巴宾斯基征", None), ("莫菲征", None), ("麦氏点压痛", None), ("反跳痛", None),
    ("肌紧张", None), ("移动性浊音", None), ("肠鸣音", None), ("双下肢水肿", None), ("凹陷性水肿", None),
]

# Modern clinical formulary (generic names + popular brand names across major specialties)
CURATED_DRUGS = [
    # 抗凝 / 抗血小板 / 溶栓 / 止血
    "华法林", "华法林钠", "普通肝素", "肝素钠", "低分子肝素", "低分子肝素钠", "低分子肝素钙",
    "依诺肝素", "依诺肝素钠", "克赛", "那屈肝素", "那屈肝素钙", "速碧林", "达肝素", "达肝素钠",
    "磺达肝癸钠", "安卓", "利伐沙班", "拜瑞妥", "阿哌沙班", "艾乐妥", "艾多沙班", "里先安",
    "达比加群酯", "泰毕全", "比伐芦定", "阿加曲班",
    "阿司匹林", "拜阿司匹灵", "氯吡格雷", "波立维", "泰嘉", "替格瑞洛", "倍林达", "普拉格雷",
    "吲哚布芬", "西洛他唑", "培达", "双嘧达莫", "替罗非班", "依替巴肽",
    "阿替普酶", "爱通立", "瑞替普酶", "替奈普酶", "尿激酶", "链激酶",
    "氨甲环酸", "妥塞敏", "酚磺乙胺", "维生素K", "鱼精蛋白", "艾曲泊帕", "阿伐曲泊帕", "重组人血小板生成素",
    # 心血管（降压 / 调脂 / 抗心衰 / 抗心律失常 / 血管活性）
    "硝苯地平", "拜新同", "氨氯地平", "络活喜", "左氨氯地平", "施慧达", "非洛地平", "波依定",
    "尼卡地平", "尼莫地平", "地尔硫卓", "合心爽", "维拉帕米",
    "卡托普利", "依那普利", "贝那普利", "洛汀新", "培哚普利", "雅施达", "福辛普利", "雷米普利",
    "氯沙坦", "科素亚", "缬沙坦", "代文", "厄贝沙坦", "安博维", "替米沙坦", "美卡素", "坎地沙坦",
    "奥美沙坦", "阿利沙坦酯", "沙库巴曲缬沙坦", "诺欣妥",
    "美托洛尔", "倍他乐克", "比索洛尔", "康忻", "博苏", "卡维地洛", "阿罗洛尔", "拉贝洛尔", "艾司洛尔", "普萘洛尔",
    "氢氯噻嗪", "吲达帕胺", "寿比山", "呋塞米", "托拉塞米", "布美他尼", "螺内酯", "安体舒通", "托伐普坦", "苏麦卡",
    "阿托伐他汀", "立普妥", "瑞舒伐他汀", "可定", "辛伐他汀", "匹伐他汀", "普伐他汀", "氟伐他汀",
    "依折麦布", "益适纯", "海博麦布", "依洛尤单抗", "瑞百安", "阿利西尤单抗", "波立达", "英克司兰", "非诺贝特", "力平之",
    "硝酸甘油", "单硝酸异山梨酯", "欣康", "依姆多", "硝酸异山梨酯", "尼可地尔", "曲美他嗪", "万爽力", "伊伐布雷定", "可兰特",
    "胺碘酮", "可达龙", "普罗帕酮", "心律平", "利多卡因", "美西律", "索他洛尔", "决奈达隆", "腺苷", "地高辛",
    "多巴胺", "多巴酚丁胺", "去甲肾上腺素", "肾上腺素", "异丙肾上腺素", "间羟胺", "去氧肾上腺素",
    "米力农", "左西孟旦", "硝普钠", "乌拉地尔", "压宁定", "酚妥拉明", "维立西呱",
    # 抗感染（青霉素 / 头孢 / 碳青霉烯 / 喹诺酮 / 大环内酯 / 抗真菌 / 抗病毒 / 抗结核）
    "青霉素", "阿莫西林", "阿莫西林克拉维酸钾", "安灭菌", "氨苄西林", "哌拉西林他唑巴坦", "特治星",
    "头孢唑林", "头孢拉定", "头孢呋辛", "西力欣", "头孢克洛", "希刻劳", "头孢丙烯",
    "头孢曲松", "罗氏芬", "头孢噻肟", "头孢他啶", "复达欣", "头孢他啶阿维巴坦", "思福妥",
    "头孢哌酮舒巴坦", "舒普深", "头孢克肟", "头孢地尼", "头孢泊肟", "头孢吡肟", "头孢西丁", "头孢美唑",
    "亚胺培南西司他丁", "泰能", "美罗培南", "美平", "厄他培南", "怡万之", "比阿培南", "氨曲南",
    "左氧氟沙星", "可乐必妥", "莫西沙星", "拜复乐", "环丙沙星", "氧氟沙星", "诺氟沙星", "奈诺沙星",
    "阿奇霉素", "希舒美", "克拉霉素", "红霉素", "罗红霉素", "克林霉素",
    "万古霉素", "稳可信", "去甲万古霉素", "替考拉宁", "他格适", "利奈唑胺", "斯沃", "达托霉素",
    "阿米卡星", "庆大霉素", "依替米星", "多西环素", "米诺环素", "替加环素", "多黏菌素", "磷霉素",
    "甲硝唑", "替硝唑", "奥硝唑", "复方磺胺甲噁唑", "呋喃妥因",
    "氟康唑", "大扶康", "伏立康唑", "威凡", "伊曲康唑", "斯皮仁诺", "泊沙康唑", "艾沙康唑",
    "卡泊芬净", "科赛斯", "米卡芬净", "两性霉素B", "特比萘芬", "制霉菌素",
    "奥司他韦", "达菲", "可威", "玛巴洛沙韦", "速福达", "帕拉米韦", "扎那米韦",
    "阿昔洛韦", "伐昔洛韦", "更昔洛韦", "膦甲酸钠", "恩替卡韦", "博路定", "替诺福韦", "韦立得", "丙酚替诺福韦",
    "奈玛特韦", "利托那韦", "莫诺拉韦", "阿兹夫定", "瑞德西韦", "索磷布韦", "拉米夫定", "多替拉韦",
    "异烟肼", "利福平", "利福喷丁", "吡嗪酰胺", "乙胺丁醇", "贝达喹啉",
    # 呼吸系统
    "布地奈德", "普米克令舒", "布地奈德福莫特罗", "信必可", "沙美特罗替卡松", "舒利迭",
    "氟替卡松", "倍氯米松", "噻托溴铵", "思力华", "异丙托溴铵", "爱全乐", "沙丁胺醇", "万托林",
    "特布他林", "博利康尼", "福莫特罗", "茚达特罗", "格隆溴铵", "氨茶碱", "多索茶碱", "茶碱缓释片",
    "孟鲁司特", "顺尔宁", "乙酰半胱氨酸", "富露施", "氨溴索", "沐舒坦", "溴己新", "羧甲司坦", "厄多司坦",
    "右美沙芬", "复方甲氧那明", "阿斯美", "可待因", "吡非尼酮", "尼达尼布", "奥马珠单抗", "度普利尤单抗",
    # 消化系统
    "奥美拉唑", "洛赛克", "兰索拉唑", "泮托拉唑", "潘妥洛克", "雷贝拉唑", "波利特", "艾司奥美拉唑", "耐信",
    "艾普拉唑", "伏诺拉生", "沃克", "法莫替丁", "雷尼替丁",
    "铝碳酸镁", "达喜", "硫糖铝", "枸橼酸铋钾", "胶体果胶铋", "瑞巴派特", "替普瑞酮", "康复新液",
    "多潘立酮", "吗丁啉", "莫沙必利", "伊托必利", "甲氧氯普胺", "昂丹司琼", "格拉司琼", "帕洛诺司琼", "阿瑞匹坦",
    "蒙脱石散", "思密达", "洛哌丁胺", "易蒙停", "双歧杆菌", "培菲康", "布拉氏酵母菌", "亿活", "地衣芽孢杆菌", "整肠生",
    "乳果糖", "杜密克", "聚乙二醇", "福松", "开塞露", "比沙可啶", "普芦卡必利", "利那洛肽",
    "美沙拉秦", "艾迪莎", "柳氮磺吡啶", "熊去氧胆酸", "优思弗", "多烯磷脂酰胆碱", "易善复",
    "异甘草酸镁", "天晴甘美", "复方甘草酸苷", "美能", "谷胱甘肽", "水飞蓟宾", "腺苷蛋氨酸", "思美泰",
    "生长抑素", "奥曲肽", "善宁", "特利加压素", "门冬氨酸鸟氨酸", "雅博司", "匹维溴铵", "得舒特", "山莨菪碱", "间苯三酚",
    # 内分泌与代谢
    "二甲双胍", "格华止", "格列美脲", "亚莫利", "格列齐特", "达美康", "格列吡嗪", "格列喹酮", "瑞格列奈", "诺和龙",
    "阿卡波糖", "拜唐苹", "伏格列波糖", "吡格列酮", "西格列汀", "捷诺维", "维格列汀", "沙格列汀", "利格列汀", "阿格列汀",
    "达格列净", "安达唐", "恩格列净", "欧唐静", "卡格列净", "恒格列净",
    "司美格鲁肽", "诺和泰", "诺和盈", "利拉鲁肽", "诺和力", "度拉糖肽", "度易达", "替尔泊肽", "穆峰达", "艾塞那肽",
    "甘精胰岛素", "来得时", "德谷胰岛素", "诺和达", "地特胰岛素", "门冬胰岛素", "诺和锐", "赖脯胰岛素", "优泌乐", "人胰岛素",
    "左甲状腺素钠", "优甲乐", "甲巯咪唑", "赛治", "丙硫氧嘧啶", "碳酸钙", "骨化三醇", "罗盖全", "阿法骨化醇",
    "阿仑膦酸钠", "福善美", "唑来膦酸", "密固达", "地舒单抗", "普罗力",
    "别嘌醇", "非布司他", "苯溴马隆", "秋水仙碱",
    # 神经 / 精神 / 镇痛 / 麻醉
    "阿托品", "甘露醇", "甘油果糖", "依达拉奉", "丁苯酞", "恩必普", "胞磷胆碱", "奥拉西坦", "吡拉西坦",
    "卡马西平", "奥卡西平", "丙戊酸钠", "德巴金", "左乙拉西坦", "开浦兰", "拉莫三嗪", "利必通", "托吡酯", "加巴喷丁", "普瑞巴林", "乐瑞卡",
    "多巴丝肼", "美多芭", "卡左双多巴", "息宁", "普拉克索", "森福罗", "罗匹尼罗", "司来吉兰", "雷沙吉兰", "金刚烷胺",
    "多奈哌齐", "安理申", "美金刚", "易倍申", "卡巴拉汀", "溴吡斯的明", "倍他司汀", "敏使朗", "氟桂利嗪", "西比灵",
    "舍曲林", "左洛复", "艾司西酞普兰", "来士普", "氟西汀", "百忧解", "帕罗西汀", "赛乐特", "氟伏沙明",
    "文拉法辛", "怡诺思", "度洛西汀", "欣百达", "米氮平", "瑞美隆", "安非他酮", "曲唑酮",
    "奥氮平", "再普乐", "利培酮", "维思通", "喹硫平", "思瑞康", "阿立哌唑", "氨磺必利", "氯氮平", "氟哌啶醇", "碳酸锂",
    "地西泮", "劳拉西泮", "阿普唑仑", "艾司唑仑", "氯硝西泮", "咪达唑仑", "唑吡坦", "思诺思", "右佐匹克隆", "佐匹克隆",
    "对乙酰氨基酚", "泰诺林", "布洛芬", "芬必得", "双氯芬酸钠", "扶他林", "洛索洛芬钠", "乐松",
    "塞来昔布", "西乐葆", "依托考昔", "安康信", "美洛昔康", "吲哚美辛", "氟比洛芬酯", "帕瑞昔布", "氨酚羟考酮",
    "曲马多", "吗啡", "羟考酮", "奥施康定", "芬太尼", "舒芬太尼", "瑞芬太尼", "哌替啶", "布托啡诺", "地佐辛", "纳洛酮",
    "丙泊酚", "依托咪酯", "右美托咪定", "七氟烷", "罗库溴铵", "顺阿曲库铵", "新斯的明", "舒更葡糖钠", "罗哌卡因", "布比卡因",
    # 糖皮质激素 / 免疫 / 风湿 / 抗过敏
    "泼尼松", "醋酸泼尼松", "泼尼松龙", "甲泼尼龙", "美卓乐", "甲强龙", "地塞米松", "氢化可的松", "倍他米松",
    "甲氨蝶呤", "来氟米特", "羟氯喹", "纷乐", "硫唑嘌呤", "环磷酰胺", "吗替麦考酚酯", "骁悉", "他克莫司", "普乐可复",
    "环孢素", "新山地明", "西罗莫司", "雷公藤多苷", "托法替布", "巴瑞替尼", "乌帕替尼",
    "阿达木单抗", "修美乐", "英夫利西单抗", "类克", "依那西普", "司库奇尤单抗", "可善挺", "托珠单抗", "雅美罗", "利妥昔单抗", "美罗华",
    "氯雷他定", "开瑞坦", "地氯雷他定", "西替利嗪", "仙特明", "左西替利嗪", "依巴斯汀", "非索非那定", "氯苯那敏", "苯海拉明", "异丙嗪",
    # 肿瘤靶向 / 免疫治疗 / 化疗
    "顺铂", "卡铂", "奥沙利铂", "紫杉醇", "多西他赛", "白蛋白紫杉醇", "吉西他滨", "培美曲塞", "氟尿嘧啶", "卡培他滨", "希罗达",
    "替吉奥", "伊立替康", "依托泊苷", "多柔比星", "表柔比星", "长春瑞滨", "替莫唑胺",
    "吉非替尼", "易瑞沙", "厄洛替尼", "特罗凯", "奥希替尼", "泰瑞沙", "阿美替尼", "伏美替尼", "克唑替尼", "阿来替尼", "洛拉替尼",
    "曲妥珠单抗", "赫赛汀", "帕妥珠单抗", "德曲妥珠单抗", "贝伐珠单抗", "安维汀", "西妥昔单抗", "爱必妥",
    "伊马替尼", "格列卫", "达沙替尼", "尼洛替尼", "伊布替尼", "泽布替尼", "索拉非尼", "仑伐替尼", "阿帕替尼", "安罗替尼",
    "帕博利珠单抗", "可瑞达", "纳武利尤单抗", "欧狄沃", "信迪利单抗", "达伯舒", "卡瑞利珠单抗", "替雷利珠单抗", "阿替利珠单抗", "度伐利尤单抗",
    "来那度胺", "硼替佐米", "达雷妥尤单抗", "维奈克拉", "他莫昔芬", "来曲唑", "阿那曲唑", "氟维司群", "恩扎卢胺", "阿比特龙",
    # 常用中成药 / 补液 / 电解质
    "氯化钠", "生理盐水", "氯化钾", "葡萄糖酸钙", "碳酸氢钠", "硫酸镁", "人血白蛋白", "静注人免疫球蛋白", "脂肪乳", "复方氨基酸",
    "连花清瘟", "藿香正气", "小柴胡颗粒", "蒲地蓝消炎口服液", "蓝芩口服液", "双黄连", "板蓝根", "感冒灵", "复方丹参滴丸",
    "速效救心丸", "麝香保心丸", "稳心颗粒", "参松养心胶囊", "通心络", "血栓通", "血塞通", "银杏叶提取物", "金纳多",
    "安宫牛黄丸", "云南白药", "片仔癀", "六味地黄丸", "逍遥丸", "归脾丸", "补中益气丸", "金匮肾气丸", "清开灵", "痰热清", "喜炎平",
]

def clean_drug_name(raw: str) -> list[str]:
    if not raw:
        return []
    s = raw.strip()
    # Strip parentheses notes like "(进口)" or "(50mg)"
    s = re.sub(r"[（(][^）)]*[）)]", "", s).strip()
    out = []
    if CJK_RE.match(s):
        out.append(s)
    # Also strip dosage form suffixes to get core generic drug name (e.g. 阿奇霉素干混悬剂 -> 阿奇霉素)
    for suf in FORMULATION_SUFFIXES:
        if s.endswith(suf) and len(s) - len(suf) >= 2:
            core = s[:-len(suf)]
            if CJK_RE.match(core):
                out.append(core)
                break
    return out

def build_clinical_pack():
    seen = set()
    lines = ["# FlowIME 医学临床综合词库（THUOCL 清华医学 1.87 万词 + 临床高频词与口语异读）\n"]

    # 1. Curated high-frequency clinical terms & explicit colloquial readings first
    for word, py in CURATED_CLINICAL:
        key = (word, py or "")
        if key in seen:
            continue
        seen.add(key)
        if py:
            lines.append(f"{word}\t{py}\t10000\n")
        else:
            lines.append(f"{word}\n")

    # 2. THUOCL_medical.txt (18,749 entries)
    thuocl_path = EXT_MED / "THUOCL_medical.txt"
    thuocl_added = 0
    if thuocl_path.exists():
        with open(thuocl_path, "r", encoding="utf-8", errors="ignore") as f:
            for line in f:
                parts = line.strip().split()
                if not parts:
                    continue
                w = parts[0]
                if not CJK_RE.match(w):
                    continue
                if (w, "") in seen:
                    continue
                seen.add((w, ""))
                lines.append(f"{w}\n")
                thuocl_added += 1

    out_path = OUT_DIR / "医学临床综合词库.txt"
    out_path.write_text("".join(lines), encoding="utf-8")
    print(f"✅ Built {out_path.name}: {len(lines)-1} entries (THUOCL: {thuocl_added}, curated: {len(CURATED_CLINICAL)})")
    return out_path

def build_drugs_pack():
    seen = set()
    lines = ["# FlowIME 临床药品与原研药词库（临床常用西药通用名/商品名 + NMPA 原研药 + 进口药）\n"]

    # High-frequency clinical drug alternate / colloquial readings
    DRUG_ALIASES = [
        ("沙库巴曲缬沙坦", "sha ku ba qu xie sha tan"),
        ("沙库巴曲缬沙坦", "sha ku ba qu jie sha tan"),
        ("缬沙坦", "xie sha tan"),
        ("缬沙坦", "jie sha tan"),
        ("氨氯地平缬沙坦", "an lv di ping xie sha tan"),
        ("氨氯地平缬沙坦", "an lv di ping jie sha tan"),
        ("缬沙坦氨氯地平", "xie sha tan an lv di ping"),
        ("缬沙坦氨氯地平", "jie sha tan an lv di ping"),
        ("缬沙坦氢氯噻嗪", "xie sha tan qing lv sai qin"),
        ("缬沙坦氢氯噻嗪", "jie sha tan qing lv sai qin"),
        ("呋塞米", "fu sai mi"),
        ("达格列净", "da ge lie jing"),
        ("恩格列净", "en ge lie jing"),
        ("卡格列净", "ka ge lie jing"),
        ("司美格鲁肽", "si mei ge lu tai"),
        ("替尔泊肽", "ti er bo tai"),
        ("利拉鲁肽", "li la lu tai"),
    ]
    for w, py in DRUG_ALIASES:
        lines.append(f"{w}\t{py}\t10000\n")
        seen.add(w)

    def add_drug(w: str):
        for cand in clean_drug_name(w):
            if cand not in seen:
                seen.add(cand)
                lines.append(f"{cand}\n")

    # 1. Curated modern clinical formulary (highest priority)
    for d in CURATED_DRUGS:
        add_drug(d)

    # 2. lvwzhen/medicine tableData.json
    lvw_path = EXT_MED / "lvwzhen_tableData.json"
    if lvw_path.exists():
        try:
            items = json.loads(lvw_path.read_text(encoding="utf-8"))
            for item in items:
                add_drug(item.get("name", ""))
                add_drug(item.get("brandName", ""))
        except Exception as e:
            print("Warning parsing lvwzhen:", e)

    # 3. dongzhenye/yuanyanyao NMPA original drugs
    yyy_tar = EXT_MED / "yuanyanyao.tar.gz"
    if yyy_tar.exists():
        try:
            with tarfile.open(yyy_tar, "r:gz") as tf:
                for m in tf.getmembers():
                    if "/data/" in m.name and m.name.endswith(".md"):
                        txt = tf.extractfile(m).read().decode("utf-8", "ignore")
                        for field in ("genericName", "productName", "brandName"):
                            mo = re.search(rf"^{field}:\s*(.+)$", txt, re.MULTILINE)
                            if mo:
                                add_drug(mo.group(1).strip().strip('"').strip("'"))
        except Exception as e:
            print("Warning parsing yuanyanyao:", e)

    # 4. Also mine drug-like entries (ending in 素/林/韦/班/普利/沙坦/他汀/洛尔/地平/拉唑/西林/头孢/单抗/替尼/霉素/沙星/西泮/卡因/肝素/胰岛素/格列/列净/格鲁肽/米松/泼尼松/酮/醇/胺/钠/钾/钙/酯/酶/片/胶囊/注射液) from THUOCL
    drug_pattern = re.compile(
        r"(霉素|沙星|西林|头孢|培南|他汀|普利|沙坦|地平|洛尔|拉唑|单抗|替尼|韦$|沙班|肝素|"
        r"西泮|卡因|胰岛素|双胍|格列|列净|格鲁肽|米松|泼尼松|芬净|康唑|那韦|拉韦|昔洛韦|"
        r"司琼|必利|替丁|他定|利嗪|噻嗪|塞米|螺内酯|匹林|格雷|瑞洛|普酶|激酶|环酸|"
        r"注射液$|胶囊$|片$|软膏$|乳膏$|滴眼液$|颗粒$|口服液$|混悬液$|喷雾剂$|贴剂$)"
    )
    thuocl_path = EXT_MED / "THUOCL_medical.txt"
    if thuocl_path.exists():
        with open(thuocl_path, "r", encoding="utf-8", errors="ignore") as f:
            for line in f:
                parts = line.strip().split()
                if parts and CJK_RE.match(parts[0]) and drug_pattern.search(parts[0]):
                    add_drug(parts[0])

    out_path = OUT_DIR / "临床药品与原研药词库.txt"
    out_path.write_text("".join(lines), encoding="utf-8")
    print(f"✅ Built {out_path.name}: {len(lines)-1} entries")
    return out_path

if __name__ == "__main__":
    build_clinical_pack()
    build_drugs_pack()
