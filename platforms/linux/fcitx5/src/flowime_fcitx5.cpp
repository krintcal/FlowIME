#include "flowime_c.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/text.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace fs = std::filesystem;

namespace {

std::string resolve_user_dir() {
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/flowime";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share/flowime";
    }
    return "/tmp/flowime";
}

std::string resolve_data_dir() {
    if (const char* env = std::getenv("FLOWIME_DATA_DIR"); env && *env) {
        return env;
    }
    const std::string user_data = resolve_user_dir() + "/data";
    for (const std::string& cand : {
             user_data,
             std::string("/usr/local/share/flowime/data"),
             std::string("/usr/share/flowime/data")}) {
        std::error_code ec;
        if (fs::exists(cand + "/base.fdict", ec) || fs::exists(cand + "/mobile.fdict", ec)) {
            return cand;
        }
    }
    return "/usr/share/flowime/data";
}

uint32_t translate_modifiers(const fcitx::KeyStates& states) {
    uint32_t mods = 0;
    if (states.test(fcitx::KeyState::Shift)) mods |= FLOW_MOD_SHIFT;
    if (states.test(fcitx::KeyState::Ctrl)) mods |= FLOW_MOD_CTRL;
    if (states.test(fcitx::KeyState::Alt)) mods |= FLOW_MOD_ALT;
    if (states.test(fcitx::KeyState::Super)) mods |= FLOW_MOD_META;
    return mods;
}

class FlowIMEFcitx5Engine;

class FlowCandidateWord final : public fcitx::CandidateWord {
public:
    FlowCandidateWord(FlowIMEFcitx5Engine* engine, size_t index, std::string text, std::string comment)
        : engine_(engine), index_(index) {
        setText(fcitx::Text(std::move(text)));
        if (!comment.empty()) {
            setComment(fcitx::Text(std::move(comment)));
        }
    }

    void select(fcitx::InputContext* ic) const override;

private:
    FlowIMEFcitx5Engine* engine_;
    size_t index_;
};

class FlowIMEFcitx5Engine final : public fcitx::InputMethodEngineV2 {
public:
    explicit FlowIMEFcitx5Engine(fcitx::Instance* instance) : instance_(instance) {
        const std::string data_dir = resolve_data_dir();
        const std::string user_dir = resolve_user_dir();
        std::error_code ec;
        fs::create_directories(user_dir, ec);
        engine_ = flow_engine_create(data_dir.c_str(), user_dir.c_str());
    }

    ~FlowIMEFcitx5Engine() override {
        if (engine_) {
            flow_engine_flush(engine_);
            flow_engine_destroy(engine_);
            engine_ = nullptr;
        }
    }

    void activate(const fcitx::InputMethodEntry&, fcitx::InputContextEvent& event) override {
        if (!engine_) return;
        auto* ic = event.inputContext();
        const std::string app = ic ? ic->program() : "";
        flow_engine_set_context(engine_, app.c_str(), "");
    }

    void deactivate(const fcitx::InputMethodEntry&, fcitx::InputContextEvent& event) override {
        if (!engine_) return;
        auto* resp = flow_engine_reset(engine_);
        flow_response_free(resp);
        if (auto* ic = event.inputContext()) {
            ic->inputPanel().reset();
            ic->updatePreedit();
            ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        }
        maybeAutoSync();
    }

    void reset(const fcitx::InputMethodEntry&, fcitx::InputContextEvent& event) override {
        if (!engine_) return;
        auto* resp = flow_engine_reset(engine_);
        flow_response_free(resp);
        if (auto* ic = event.inputContext()) {
            ic->inputPanel().reset();
            ic->updatePreedit();
            ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        }
    }

    void selectCandidate(fcitx::InputContext* ic, size_t index) {
        if (!engine_ || !ic) return;
        auto* resp = flow_engine_select_candidate(engine_, index);
        applyResponse(ic, resp);
        flow_response_free(resp);
    }

    void keyEvent(const fcitx::InputMethodEntry&, fcitx::KeyEvent& keyEvent) override {
        if (!engine_) return;
        auto* ic = keyEvent.inputContext();
        if (!ic) return;

        const auto key = keyEvent.key();
        const auto sym = key.sym();
        const uint32_t mods = translate_modifiers(key.states());

        // Handle Shift tap-to-toggle on release
        if (keyEvent.isRelease()) {
            if (shift_tap_pending_ && (sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R)) {
                shift_tap_pending_ = false;
                auto* resp = flow_engine_handle_key(engine_, FLOW_KEY_SHIFT_TOGGLE, 0, nullptr);
                applyResponse(ic, resp);
                flow_response_free(resp);
                keyEvent.filterAndAccept();
            }
            return;
        }

        if (sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R) {
            shift_tap_pending_ = true;
            return;
        }
        shift_tap_pending_ = false;

        FlowKeyCode code = FLOW_KEY_UNKNOWN;
        std::string utf8;

        if ((mods == FLOW_MOD_CTRL) && (sym == FcitxKey_period)) {
            code = FLOW_KEY_TOGGLE_PUNCTUATION;
        } else if ((mods == (FLOW_MOD_CTRL | FLOW_MOD_SHIFT)) && (sym == FcitxKey_F || sym == FcitxKey_f)) {
            code = FLOW_KEY_TOGGLE_TRADITIONAL;
        } else if ((mods == FLOW_MOD_ALT) && (sym == FcitxKey_Down)) {
            code = FLOW_KEY_TOGGLE_EXPAND_GRID;
        } else if ((mods == FLOW_MOD_SHIFT) && (sym == FcitxKey_Left)) {
            code = FLOW_KEY_SEGMENT_LEFT;
        } else if ((mods == FLOW_MOD_SHIFT) && (sym == FcitxKey_Right)) {
            code = FLOW_KEY_SEGMENT_RIGHT;
        } else if (mods & (FLOW_MOD_CTRL | FLOW_MOD_ALT | FLOW_MOD_META)) {
            return;
        } else {
            switch (sym) {
                case FcitxKey_BackSpace: code = FLOW_KEY_BACKSPACE; break;
                case FcitxKey_Delete:    code = FLOW_KEY_DELETE; break;
                case FcitxKey_Return:
                case FcitxKey_KP_Enter:  code = FLOW_KEY_ENTER; break;
                case FcitxKey_space:     code = FLOW_KEY_SPACE; break;
                case FcitxKey_Escape:    code = FLOW_KEY_ESCAPE; break;
                case FcitxKey_Tab:       code = FLOW_KEY_TAB; break;
                case FcitxKey_Left:      code = FLOW_KEY_LEFT; break;
                case FcitxKey_Right:     code = FLOW_KEY_RIGHT; break;
                case FcitxKey_Up:        code = FLOW_KEY_UP; break;
                case FcitxKey_Down:      code = FLOW_KEY_DOWN; break;
                case FcitxKey_Page_Up:   code = FLOW_KEY_PAGE_UP; break;
                case FcitxKey_Page_Down: code = FLOW_KEY_PAGE_DOWN; break;
                case FcitxKey_Home:      code = FLOW_KEY_HOME; break;
                case FcitxKey_End:       code = FLOW_KEY_END; break;
                default: {
                    if (sym >= 0x20 && sym <= 0x7e) {
                        code = FLOW_KEY_CHAR;
                        utf8.push_back(static_cast<char>(sym));
                    }
                    break;
                }
            }
        }

        if (code == FLOW_KEY_UNKNOWN) return;

        auto* resp = flow_engine_handle_key(engine_, code, mods, utf8.empty() ? nullptr : utf8.c_str());
        if (resp && resp->consumed) {
            applyResponse(ic, resp);
            keyEvent.filterAndAccept();
        }
        flow_response_free(resp);
    }

private:
    fcitx::Instance* instance_ = nullptr;
    FlowEngineHandle* engine_ = nullptr;
    bool shift_tap_pending_ = false;
    std::chrono::steady_clock::time_point last_sync_check_{};

    void applyResponse(fcitx::InputContext* ic, const FlowResponseC* resp) {
        if (!resp || !ic) return;

        if (resp->commit_text && *resp->commit_text) {
            ic->commitString(resp->commit_text);
        }

        auto& panel = ic->inputPanel();
        panel.reset();

        if (resp->composing && resp->preedit_display && *resp->preedit_display) {
            fcitx::Text preedit(resp->preedit_display);
            preedit.setCursor(static_cast<int>(resp->preedit_caret));
            if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
                panel.setClientPreedit(preedit);
            } else {
                panel.setPreedit(preedit);
            }
        }

        if (resp->aux_hint && *resp->aux_hint) {
            panel.setAuxUp(fcitx::Text(resp->aux_hint));
        }

        if ((resp->composing || resp->prediction_mode) && resp->candidates && resp->candidate_count > 0) {
            auto candList = std::make_unique<fcitx::CommonCandidateList>();
            candList->setPageSize(static_cast<int>(resp->candidate_count));
            for (size_t i = 0; i < resp->candidate_count; ++i) {
                std::string text = resp->candidates[i].text ? resp->candidates[i].text : "";
                std::string comment = resp->candidates[i].comment ? resp->candidates[i].comment : "";
                candList->append(std::make_unique<FlowCandidateWord>(this, i, std::move(text), std::move(comment)));
            }
            if (resp->highlighted_index < resp->candidate_count) {
                candList->setGlobalCursorIndex(static_cast<int>(resp->highlighted_index));
            }
            panel.setCandidateList(std::move(candList));
        }

        ic->updatePreedit();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }

    void maybeAutoSync() {
        if (!engine_) return;
        const auto now = std::chrono::steady_clock::now();
        if (last_sync_check_.time_since_epoch().count() != 0 &&
            std::chrono::duration_cast<std::chrono::seconds>(now - last_sync_check_).count() < 300) {
            return;
        }
        last_sync_check_ = now;
        if (char* cfg = flow_engine_get_sync_config_json(engine_)) {
            const std::string s(cfg);
            flow_string_free(cfg);
            if (s.find("\"autoSyncEnabled\":true") != std::string::npos) {
                if (char* rep = flow_engine_sync_if_needed_json(engine_, "")) {
                    flow_string_free(rep);
                }
            }
        }
    }
};

void FlowCandidateWord::select(fcitx::InputContext* ic) const {
    if (engine_) engine_->selectCandidate(ic, index_);
}

class FlowIMEFcitx5Factory final : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance* create(fcitx::AddonManager* manager) override {
        return new FlowIMEFcitx5Engine(manager->instance());
    }
};

} // namespace

FCITX_ADDON_FACTORY(FlowIMEFcitx5Factory)
