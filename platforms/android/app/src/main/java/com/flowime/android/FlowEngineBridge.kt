package com.flowime.android

import org.json.JSONObject

data class AndroidResponse(
    val consumed: Boolean,
    val composing: Boolean,
    val chineseMode: Boolean,
    val commitText: String?,
    val preedit: String,
    val candidates: List<String>
)

class FlowEngineBridge(dataDir: String, userDir: String) {
    companion object {
        init {
            System.loadLibrary("flowime_jni")
        }
        const val KEY_CHAR = 1
        const val KEY_BACKSPACE = 2
        const val KEY_ENTER = 4
        const val KEY_SPACE = 5
    }

    private var handle: Long = nativeCreate(dataDir, userDir)

    val isReady: Boolean get() = handle != 0L

    fun handleKey(keyCode: Int, text: String? = null): AndroidResponse =
        parse(nativeHandleKey(handle, keyCode, text))

    fun selectCandidate(index: Int): AndroidResponse =
        parse(nativeSelectCandidate(handle, index))

    fun commitRaw(): AndroidResponse = parse(nativeCommitRaw(handle))

    fun reset(): AndroidResponse = parse(nativeReset(handle))

    fun setChineseMode(chinese: Boolean) = nativeSetChineseMode(handle, chinese)

    fun predictNextKeys(): FloatArray = nativePredictNextKeys(handle)

    fun syncIfNeeded(syncDir: String): String = nativeSyncIfNeeded(handle, syncDir)

    fun flush() = nativeFlush(handle)

    fun close() {
        if (handle != 0L) {
            nativeDestroy(handle)
            handle = 0L
        }
    }

    private fun parse(raw: String): AndroidResponse {
        val obj = JSONObject(raw)
        val candsArr = obj.optJSONArray("candidates")
        val cands = mutableListOf<String>()
        if (candsArr != null) {
            for (i in 0 until candsArr.length()) {
                cands.add(candsArr.optString(i, ""))
            }
        }
        val commit = if (obj.isNull("commitText")) null else obj.optString("commitText")
        return AndroidResponse(
            consumed = obj.optBoolean("consumed", false),
            composing = obj.optBoolean("composing", false),
            chineseMode = obj.optBoolean("chineseMode", true),
            commitText = commit,
            preedit = obj.optString("preedit", ""),
            candidates = cands
        )
    }

    private external fun nativeCreate(dataDir: String, userDir: String): Long
    private external fun nativeDestroy(ptr: Long)
    private external fun nativeHandleKey(ptr: Long, keyCode: Int, text: String?): String
    private external fun nativeSelectCandidate(ptr: Long, index: Int): String
    private external fun nativeCommitRaw(ptr: Long): String
    private external fun nativeReset(ptr: Long): String
    private external fun nativeSetChineseMode(ptr: Long, chinese: Boolean)
    private external fun nativePredictNextKeys(ptr: Long): FloatArray
    private external fun nativeSyncIfNeeded(ptr: Long, syncDir: String): String
    private external fun nativeFlush(ptr: Long)
}
