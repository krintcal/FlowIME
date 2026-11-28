#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace flowime {

// Pluggable on-device long-sentence reranker interface (supports built-in heuristic or CoreML / ANE / ONNX)
class IReranker {
public:
    virtual ~IReranker() = default;

    // Given left context and Top-K sentence candidates, returns per-candidate delta score adjustments.
    // Must complete fast (< 4ms budget enforced by caller).
    virtual std::vector<double> score_candidates(
        std::string_view context_before,
        const std::vector<std::string>& candidates
    ) const = 0;

    virtual std::string name() const = 0;
};

// Built-in lightweight coherence reranker (zero external weights; boosts natural long sentences)
class HeuristicCoherenceReranker final : public IReranker {
public:
    std::vector<double> score_candidates(
        std::string_view context_before,
        const std::vector<std::string>& candidates
    ) const override;

    std::string name() const override { return "BuiltinCoherenceReranker"; }
};

} // namespace flowime
