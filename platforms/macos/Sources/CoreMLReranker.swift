import CoreML
import Foundation

// Pluggable on-device CoreML / Apple Neural Engine reranker bridge
final class CoreMLRerankerBridge {
    static let shared = CoreMLRerankerBridge()

    private var mlModel: MLModel?
    private(set) var modelLoaded: Bool = false

    static var modelsDirectory: String {
        return (EngineBridge.resolveUserDir() as NSString).appendingPathComponent("models")
    }

    static var expectedModelPath: String {
        return (modelsDirectory as NSString).appendingPathComponent("reranker.mlmodelc")
    }

    var statusDescription: String {
        if modelLoaded {
            return "已加载 CoreML 模型（Apple Neural Engine 硬件加速中）"
        }
        return "已启用内置长句语义连贯度重排（放入 reranker.mlmodelc 可自动启用 ANE 神经重排）"
    }

    private init() {
        try? FileManager.default.createDirectory(atPath: Self.modelsDirectory, withIntermediateDirectories: true)
        loadIfAvailable()
    }

    func loadIfAvailable() {
        let path = Self.expectedModelPath
        guard FileManager.default.fileExists(atPath: path) else {
            mlModel = nil
            modelLoaded = false
            return
        }
        let cfg = MLModelConfiguration()
        cfg.computeUnits = .all // Prefer Apple Neural Engine + GPU + CPU
        if let model = try? MLModel(contentsOf: URL(fileURLWithPath: path), configuration: cfg) {
            mlModel = model
            modelLoaded = true
        } else {
            mlModel = nil
            modelLoaded = false
        }
    }
}
