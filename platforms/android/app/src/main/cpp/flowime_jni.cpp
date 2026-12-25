#include "flowime_c.h"
#include <jni.h>
#include <sstream>
#include <string>
#include <string_view>

namespace {

std::string jstr_to_utf8(JNIEnv* env, jstring s) {
    if (!s) return "";
    const char* chars = env->GetStringUTFChars(s, nullptr);
    if (!chars) return "";
    std::string out(chars);
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

jstring response_to_jstring(JNIEnv* env, FlowResponseC* resp) {
    if (!resp) {
        return env->NewStringUTF("{\"consumed\":false,\"composing\":false,\"chineseMode\":true,\"preedit\":\"\",\"candidates\":[]}");
    }
    std::ostringstream oss;
    oss << "{\"consumed\":" << (resp->consumed ? "true" : "false")
        << ",\"composing\":" << (resp->composing ? "true" : "false")
        << ",\"chineseMode\":" << (resp->chinese_mode ? "true" : "false")
        << ",\"commitText\":";
    if (resp->commit_text) oss << "\"" << json_escape(resp->commit_text) << "\"";
    else oss << "null";
    oss << ",\"preedit\":\"" << json_escape(resp->preedit_display ? resp->preedit_display : "") << "\""
        << ",\"candidates\":[";
    if (resp->candidates) {
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            if (i > 0) oss << ",";
            oss << "\"" << json_escape(resp->candidates[i].text ? resp->candidates[i].text : "") << "\"";
        }
    }
    oss << "]}";
    flow_response_free(resp);
    return env->NewStringUTF(oss.str().c_str());
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeCreate(JNIEnv* env, jobject, jstring dataDir, jstring userDir) {
    const auto d = jstr_to_utf8(env, dataDir);
    const auto u = jstr_to_utf8(env, userDir);
    auto* handle = flow_engine_create(d.c_str(), u.c_str());
    return reinterpret_cast<jlong>(handle);
}

JNIEXPORT void JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeDestroy(JNIEnv*, jobject, jlong ptr) {
    if (ptr != 0) flow_engine_destroy(reinterpret_cast<FlowEngineHandle*>(ptr));
}

JNIEXPORT jstring JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeHandleKey(JNIEnv* env, jobject, jlong ptr, jint keyCode, jstring text) {
    auto* h = reinterpret_cast<FlowEngineHandle*>(ptr);
    if (!h) return response_to_jstring(env, nullptr);
    const auto t = jstr_to_utf8(env, text);
    auto* resp = flow_engine_handle_key(h, static_cast<FlowKeyCode>(keyCode), 0, t.empty() ? nullptr : t.c_str());
    return response_to_jstring(env, resp);
}

JNIEXPORT jstring JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeSelectCandidate(JNIEnv* env, jobject, jlong ptr, jint index) {
    auto* h = reinterpret_cast<FlowEngineHandle*>(ptr);
    if (!h || index < 0) return response_to_jstring(env, nullptr);
    return response_to_jstring(env, flow_engine_select_candidate(h, static_cast<size_t>(index)));
}

JNIEXPORT jstring JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeCommitRaw(JNIEnv* env, jobject, jlong ptr) {
    auto* h = reinterpret_cast<FlowEngineHandle*>(ptr);
    return response_to_jstring(env, h ? flow_engine_commit_raw(h) : nullptr);
}

JNIEXPORT jstring JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeReset(JNIEnv* env, jobject, jlong ptr) {
    auto* h = reinterpret_cast<FlowEngineHandle*>(ptr);
    return response_to_jstring(env, h ? flow_engine_reset(h) : nullptr);
}

JNIEXPORT void JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeSetChineseMode(JNIEnv*, jobject, jlong ptr, jboolean chinese) {
    if (auto* h = reinterpret_cast<FlowEngineHandle*>(ptr)) {
        flow_engine_set_chinese_mode(h, chinese == JNI_TRUE, false);
    }
}

JNIEXPORT jfloatArray JNICALL
Java_com_flowime_android_FlowEngineBridge_nativePredictNextKeys(JNIEnv* env, jobject, jlong ptr) {
    float probs[26]{};
    if (auto* h = reinterpret_cast<FlowEngineHandle*>(ptr)) {
        flow_engine_predict_next_keys(h, probs);
    }
    jfloatArray out = env->NewFloatArray(26);
    if (out) env->SetFloatArrayRegion(out, 0, 26, probs);
    return out;
}

JNIEXPORT jstring JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeSyncIfNeeded(JNIEnv* env, jobject, jlong ptr, jstring syncDir) {
    auto* h = reinterpret_cast<FlowEngineHandle*>(ptr);
    if (!h) return env->NewStringUTF("{\"success\":false,\"skipped\":false,\"message\":\"引擎未初始化\"}");
    const auto dir = jstr_to_utf8(env, syncDir);
    char* raw = flow_engine_sync_if_needed_json(h, dir.c_str());
    jstring res = env->NewStringUTF(raw ? raw : "{\"success\":false}");
    flow_string_free(raw);
    return res;
}

JNIEXPORT void JNICALL
Java_com_flowime_android_FlowEngineBridge_nativeFlush(JNIEnv*, jobject, jlong ptr) {
    if (auto* h = reinterpret_cast<FlowEngineHandle*>(ptr)) flow_engine_flush(h);
}

} // extern "C"
