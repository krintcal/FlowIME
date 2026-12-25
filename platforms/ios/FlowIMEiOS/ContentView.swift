import SwiftUI

struct ContentView: View {
    @State private var schema: UInt32 = FlowEngineWrapper.shared.getSchema()
    @State private var autoSync: Bool = FlowEngineWrapper.shared.getSyncConfig().autoSyncEnabled
    @State private var syncStatus: String = "未同步"
    @State private var testText: String = ""

    var body: some View {
        NavigationStack {
            List {
                Section("启用键盘") {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("前往「设置 → 通用 → 键盘 → 键盘 → 添加新键盘」，选择「流光拼音」并开启「允许完全访问」以启用 iCloud 多端同步。")
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                    Button("打开系统键盘设置") {
                        if let url = URL(string: UIApplication.openSettingsURLString) {
                            UIApplication.shared.open(url)
                        }
                    }
                }

                Section("拼音方案") {
                    Picker("输入方案", selection: $schema) {
                        Text("全拼").tag(UInt32(0))
                        Text("小鹤双拼").tag(UInt32(1))
                        Text("自然码").tag(UInt32(2))
                        Text("微软双拼").tag(UInt32(3))
                        Text("搜狗双拼").tag(UInt32(4))
                    }
                    .onChange(of: schema) { _, val in
                        FlowEngineWrapper.shared.setSchema(val)
                    }
                }

                Section("iCloud Drive 多端同步（CRDT）") {
                    Toggle("后台自动同步", isOn: $autoSync)
                        .onChange(of: autoSync) { _, enabled in
                            let dir = FlowEngineWrapper.defaultICloudSyncDir() ?? ""
                            FlowEngineWrapper.shared.setSyncConfig(syncDir: dir, autoSyncEnabled: enabled, intervalMinutes: 15)
                        }
                    Button("立即与 Mac / Windows 同步") {
                        guard let dir = FlowEngineWrapper.defaultICloudSyncDir() else {
                            syncStatus = "请在系统设置中登录 iCloud Drive"
                            return
                        }
                        FlowEngineWrapper.shared.setSyncConfig(syncDir: dir, autoSyncEnabled: autoSync, intervalMinutes: 15)
                        let rep = FlowEngineWrapper.shared.syncIfNeeded(dir)
                        syncStatus = rep.message
                    }
                    Text(syncStatus)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }

                Section("打字体验") {
                    TextField("点击此处切到「流光拼音」测试上滑数字符号与智能纠错…", text: $testText)
                }
            }
            .navigationTitle("FlowIME 流光拼音")
        }
    }
}
