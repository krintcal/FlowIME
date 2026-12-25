package com.flowime.android

import android.graphics.Color
import android.graphics.RectF
import android.inputmethodservice.InputMethodService
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.Button
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextView
import java.io.File
import kotlin.math.hypot
import kotlin.math.min

class FlowInputMethodService : InputMethodService() {
    private var bridge: FlowEngineBridge? = null
    private lateinit var preeditView: TextView
    private lateinit var candidateRow: LinearLayout
    private var chineseMode = true
    private var nextKeyProbs = FloatArray(26) { 1f / 26f }
    private val keyButtons = mutableListOf<Triple<String, String, Button>>()

    private val rows = listOf(
        listOf("q" to "1", "w" to "2", "e" to "3", "r" to "4", "t" to "5", "y" to "6", "u" to "7", "i" to "8", "o" to "9", "p" to "0"),
        listOf("a" to "@", "s" to "#", "d" to "$", "f" to "%", "g" to "&", "h" to "*", "j" to "(", "k" to ")", "l" to "—"),
        listOf("z" to "，", "x" to "。", "c" to "？", "v" to "！", "b" to "：", "n" to "；", "m" to "、")
    )

    override fun onCreate() {
        super.onCreate()
        val dataDir = File(filesDir, "data").apply { mkdirs() }
        val userDir = File(filesDir, "user").apply { mkdirs() }
        ensureMobileDictExtracted(dataDir)
        bridge = FlowEngineBridge(dataDir.absolutePath, userDir.absolutePath)
    }

    override fun onDestroy() {
        bridge?.flush()
        bridge?.close()
        bridge = null
        super.onDestroy()
    }

    override fun onFinishInputView(finishingInput: Boolean) {
        super.onFinishInputView(finishingInput)
        bridge?.reset()
        bridge?.flush()
    }

    override fun onStartInputView(info: EditorInfo?, restarting: Boolean) {
        super.onStartInputView(info, restarting)
        bridge?.let { nextKeyProbs = it.predictNextKeys() }
    }

    private fun ensureMobileDictExtracted(dataDir: File) {
        val target = File(dataDir, "mobile.fdict")
        if (target.exists() && target.length() > 0) return
        runCatching {
            assets.open("mobile.fdict").use { input ->
                target.outputStream().use { output -> input.copyTo(output) }
            }
        }
    }

    override fun onCreateInputView(): View {
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#ECEEF2"))
            setPadding(8, 8, 8, 12)
        }

        preeditView = TextView(this).apply {
            textSize = 12f
            setTextColor(Color.parseColor("#0A7AFF"))
            setPadding(12, 2, 12, 2)
        }
        root.addView(preeditView)

        val scroll = HorizontalScrollView(this).apply { isHorizontalScrollBarEnabled = false }
        candidateRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = 96
        }
        scroll.addView(candidateRow)
        root.addView(scroll)

        keyButtons.clear()
        val keysBox = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        var touchDownY = 0f
        var activeKey: Triple<String, String, Button>? = null

        keysBox.setOnTouchListener { v, ev ->
            when (ev.action) {
                MotionEvent.ACTION_DOWN -> {
                    touchDownY = ev.y
                    activeKey = resolveLetterKey(ev.x, ev.y, v)
                    true
                }
                MotionEvent.ACTION_UP -> {
                    val chosen = activeKey
                    activeKey = null
                    if (chosen != null) {
                        val dy = touchDownY - ev.y
                        if (dy > 48f) {
                            val raw = bridge?.commitRaw()
                            raw?.commitText?.let { currentInputConnection?.commitText(it, 1) }
                            currentInputConnection?.commitText(chosen.second, 1)
                            renderCandidates("", emptyList())
                        } else {
                            applyResponse(bridge?.handleKey(FlowEngineBridge.KEY_CHAR, chosen.first))
                        }
                    }
                    true
                }
                else -> false
            }
        }

        for (row in rows) {
            val rowView = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_HORIZONTAL
            }
            for ((ch, swipe) in row) {
                val btn = Button(this).apply {
                    text = "$swipe\n$ch"
                    isAllCaps = false
                    isClickable = false
                    textSize = 14f
                    setPadding(0, 6, 0, 6)
                }
                val lp = LinearLayout.LayoutParams(0, 124, 1f).apply { setMargins(4, 4, 4, 4) }
                rowView.addView(btn, lp)
                keyButtons.add(Triple(ch, swipe, btn))
            }
            keysBox.addView(rowView)
        }
        root.addView(keysBox)

        // Bottom control row
        val bottom = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        fun ctrlBtn(label: String, weight: Float, onClick: () -> Unit): Button =
            Button(this).apply {
                text = label
                isAllCaps = false
                setOnClickListener { onClick() }
                layoutParams = LinearLayout.LayoutParams(0, 118, weight).apply { setMargins(4, 6, 4, 2) }
            }

        bottom.addView(ctrlBtn("中/英", 1.5f) {
            chineseMode = !chineseMode
            bridge?.setChineseMode(chineseMode)
            bridge?.reset()
            renderCandidates("", emptyList())
        })
        bottom.addView(ctrlBtn("流光空格", 4.5f) {
            val resp = bridge?.handleKey(FlowEngineBridge.KEY_SPACE)
            if (resp != null && !resp.consumed) currentInputConnection?.commitText(" ", 1)
            applyResponse(resp)
        })
        bottom.addView(ctrlBtn("⌫", 1.6f) {
            val resp = bridge?.handleKey(FlowEngineBridge.KEY_BACKSPACE)
            if (resp != null && !resp.consumed) currentInputConnection?.deleteSurroundingText(1, 0)
            applyResponse(resp)
        })
        bottom.addView(ctrlBtn("完成", 1.8f) {
            val resp = bridge?.handleKey(FlowEngineBridge.KEY_ENTER)
            if (resp != null && !resp.consumed) currentInputConnection?.commitText("\n", 1)
            applyResponse(resp)
        })
        root.addView(bottom)
        return root
    }

    private fun resolveLetterKey(x: Float, y: Float, container: View): Triple<String, String, Button>? {
        val cLoc = IntArray(2)
        container.getLocationOnScreen(cLoc)
        val sx = cLoc[0] + x
        val sy = cLoc[1] + y
        var best: Triple<String, String, Button>? = null
        var bestDist = Float.MAX_VALUE
        for (triple in keyButtons) {
            val bLoc = IntArray(2)
            triple.third.getLocationOnScreen(bLoc)
            val rect = RectF(
                bLoc[0].toFloat() - 28f, bLoc[1].toFloat() - 20f,
                (bLoc[0] + triple.third.width).toFloat() + 28f,
                (bLoc[1] + triple.third.height).toFloat() + 20f
            )
            if (!rect.contains(sx, sy)) continue
            val cx = bLoc[0] + triple.third.width / 2f
            val cy = bLoc[1] + triple.third.height / 2f
            val rawDist = hypot(sx - cx, sy - cy)
            val ch = triple.first[0]
            val p = if (ch in 'a'..'z') nextKeyProbs[ch - 'a'] else 0f
            val weighted = rawDist / (1f + min(0.32f, p * 1.4f))
            if (weighted < bestDist) {
                bestDist = weighted
                best = triple
            }
        }
        return best
    }

    private fun applyResponse(resp: AndroidResponse?) {
        if (resp == null) return
        if (!resp.commitText.isNullOrEmpty()) {
            currentInputConnection?.commitText(resp.commitText, 1)
        }
        chineseMode = resp.chineseMode
        renderCandidates(resp.preedit, resp.candidates)
        bridge?.let { nextKeyProbs = it.predictNextKeys() }
    }

    private fun renderCandidates(preedit: String, candidates: List<String>) {
        preeditView.text = preedit
        candidateRow.removeAllViews()
        candidates.forEachIndexed { idx, text ->
            val tv = TextView(this).apply {
                this.text = text
                textSize = 17f
                setPadding(24, 12, 24, 12)
                setTextColor(if (idx == 0) Color.WHITE else Color.parseColor("#1A1C1E"))
                if (idx == 0) setBackgroundColor(Color.parseColor("#0A7AFF"))
                setOnClickListener { applyResponse(bridge?.selectCandidate(idx)) }
            }
            candidateRow.addView(tv)
        }
    }
}
