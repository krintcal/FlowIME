import Foundation
import Security

enum AIProviderKind: String, Codable, CaseIterable, Identifiable {
    case ollama = "ollama"
    case openaiCompatible = "openai"

    var id: String { rawValue }
    var title: String {
        switch self {
        case .ollama: return "本地 Ollama（零离机）"
        case .openaiCompatible: return "自带 Key（OpenAI 兼容 API）"
        }
    }
}

struct AIPromptTemplate: Codable, Identifiable, Equatable {
    var id: String
    var name: String
    var systemPrompt: String

    static let defaults: [AIPromptTemplate] = [
        AIPromptTemplate(
            id: "polish",
            name: "润色优化",
            systemPrompt: "请将下面文本润色得更加自然、专业、简洁，保持原意不变。仅直接输出润色后的结果，不要附加解释。"
        ),
        AIPromptTemplate(
            id: "translate",
            name: "中英互译",
            systemPrompt: "如果输入以中文为主请译为地道英文，如果以英文为主请译为流畅中文，准确保留专业术语。仅直接输出译文，不要解释。"
        ),
        AIPromptTemplate(
            id: "soap",
            name: "临床病历整理",
            systemPrompt: "请将下面临床记录整理为规范的中文病历或 SOAP 要点（主诉/现病史/体征与评估/诊疗计划），仅输出整理结果。"
        ),
        AIPromptTemplate(
            id: "summarize",
            name: "专业要点提炼",
            systemPrompt: "请将下面内容提炼为简洁清晰的分点总结，保留关键专业术语与数据，直接输出结果。"
        ),
    ]
}

struct AIConfig: Codable, Equatable {
    var enabled: Bool = false
    var provider: AIProviderKind = .ollama
    var endpoint: String = "http://127.0.0.1:11434/api/chat"
    var model: String = "qwen2.5:7b"
    var templates: [AIPromptTemplate] = AIPromptTemplate.defaults
}

/// Strictly opt-in AI helper (default OFF). Never fires on regular typing;
/// only invoked when user explicitly presses Ctrl+Opt+A or clicks "Test Connection" in Settings.
final class AIAssistantService {
    static let shared = AIAssistantService()

    private let defaults = UserDefaults(suiteName: "com.flowime.shared") ?? .standard
    private let configKey = "FlowIME.aiConfig.v1"
    private let keychainService = "com.flowime.ai"
    private let keychainAccount = "apikey"

    private init() {}

    var config: AIConfig {
        get {
            guard let data = defaults.data(forKey: configKey),
                  let decoded = try? JSONDecoder().decode(AIConfig.self, from: data) else {
                return AIConfig()
            }
            var cfg = decoded
            if cfg.templates.isEmpty { cfg.templates = AIPromptTemplate.defaults }
            return cfg
        }
        set {
            if let data = try? JSONEncoder().encode(newValue) {
                defaults.set(data, forKey: configKey)
                defaults.synchronize()
                FlowNotifications.broadcastSettingsChanged()
            }
        }
    }

    func loadAPIKey() -> String {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: keychainService,
            kSecAttrAccount as String: keychainAccount,
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne,
        ]
        var result: AnyObject?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        guard status == errSecSuccess, let data = result as? Data,
              let key = String(data: data, encoding: .utf8) else {
            return ""
        }
        return key
    }

    func saveAPIKey(_ key: String) {
        let trimmed = key.trimmingCharacters(in: .whitespacesAndNewlines)
        let baseQuery: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: keychainService,
            kSecAttrAccount as String: keychainAccount,
        ]
        SecItemDelete(baseQuery as CFDictionary)
        guard !trimmed.isEmpty, let data = trimmed.data(using: .utf8) else { return }
        var addQuery = baseQuery
        addQuery[kSecValueData as String] = data
        addQuery[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock
        SecItemAdd(addQuery as CFDictionary, nil)
    }

    func testConnection(completion: @escaping (Bool, String) -> Void) {
        let tpl = AIPromptTemplate(id: "ping", name: "测试", systemPrompt: "请仅回复 OK 两个字母。")
        runAction(template: tpl, input: "ping", ignoreEnabledFlag: true) { result in
            switch result {
            case .success(let text):
                completion(true, "连接成功：\(text.prefix(40))")
            case .failure(let err):
                completion(false, "连接失败：\(err.localizedDescription)")
            }
        }
    }

    func runAction(
        template: AIPromptTemplate,
        input: String,
        ignoreEnabledFlag: Bool = false,
        completion: @escaping (Result<String, Error>) -> Void
    ) {
        let cfg = config
        if !ignoreEnabledFlag && !cfg.enabled {
            DispatchQueue.main.async {
                completion(.failure(NSError(domain: "FlowIME.AI", code: 1, userInfo: [NSLocalizedDescriptionKey: "AI 快捷增强未开启"])))
            }
            return
        }
        let trimmedInput = input.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedInput.isEmpty else {
            DispatchQueue.main.async {
                completion(.failure(NSError(domain: "FlowIME.AI", code: 2, userInfo: [NSLocalizedDescriptionKey: "请先选中文本或刚输入一句话"])))
            }
            return
        }
        guard let url = URL(string: cfg.endpoint.trimmingCharacters(in: .whitespacesAndNewlines)) else {
            DispatchQueue.main.async {
                completion(.failure(NSError(domain: "FlowIME.AI", code: 3, userInfo: [NSLocalizedDescriptionKey: "接口地址格式无效"])))
            }
            return
        }

        var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")

        let messages: [[String: String]] = [
            ["role": "system", "content": template.systemPrompt],
            ["role": "user", "content": trimmedInput],
        ]

        var body: [String: Any] = [
            "model": cfg.model,
            "messages": messages,
            "stream": false,
        ]
        if cfg.provider == .openaiCompatible {
            let apiKey = loadAPIKey()
            if !apiKey.isEmpty {
                req.setValue("Bearer \(apiKey)", forHTTPHeaderField: "Authorization")
            }
            body["temperature"] = 0.3
        }

        guard let httpBody = try? JSONSerialization.data(withJSONObject: body) else {
            DispatchQueue.main.async {
                completion(.failure(NSError(domain: "FlowIME.AI", code: 4, userInfo: [NSLocalizedDescriptionKey: "请求编码失败"])))
            }
            return
        }
        req.httpBody = httpBody

        URLSession.shared.dataTask(with: req) { data, response, error in
            if let error = error {
                DispatchQueue.main.async { completion(.failure(error)) }
                return
            }
            guard let http = response as? HTTPURLResponse, let data = data else {
                DispatchQueue.main.async {
                    completion(.failure(NSError(domain: "FlowIME.AI", code: 5, userInfo: [NSLocalizedDescriptionKey: "无响应数据"])))
                }
                return
            }
            guard (200...299).contains(http.statusCode) else {
                let msg = String(data: data, encoding: .utf8)?.prefix(160) ?? "HTTP \(http.statusCode)"
                DispatchQueue.main.async {
                    completion(.failure(NSError(domain: "FlowIME.AI", code: http.statusCode, userInfo: [NSLocalizedDescriptionKey: "HTTP \(http.statusCode): \(msg)"])))
                }
                return
            }

            if let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
                // Ollama format: { "message": { "content": "..." } }
                if let msg = obj["message"] as? [String: Any], let content = msg["content"] as? String {
                    let clean = content.trimmingCharacters(in: .whitespacesAndNewlines)
                    DispatchQueue.main.async { completion(.success(clean)) }
                    return
                }
                // OpenAI-compatible format: { "choices": [{ "message": { "content": "..." } }] }
                if let choices = obj["choices"] as? [[String: Any]],
                   let first = choices.first,
                   let msg = first["message"] as? [String: Any],
                   let content = msg["content"] as? String {
                    let clean = content.trimmingCharacters(in: .whitespacesAndNewlines)
                    DispatchQueue.main.async { completion(.success(clean)) }
                    return
                }
            }
            DispatchQueue.main.async {
                completion(.failure(NSError(domain: "FlowIME.AI", code: 6, userInfo: [NSLocalizedDescriptionKey: "无法解析模型响应"])))
            }
        }.resume()
    }
}
