import UIKit

/// Pure-UIKit QWERTY keyboard with swipe-up digits/symbols and DAG-driven dynamic touch-target expansion.
/// Keeps Keyboard Extension peak memory strictly under ~15 MB alongside mmap'd 23 MB mobile.fdict.
final class FlowKeyboardView: UIView {
    struct KeyDef {
        let primary: String
        let swipeUp: String
        let frame: CGRect
        let button: UIButton
        let isLetter: Bool
    }

    var onCharacterTap: ((String) -> Void)?
    var onSwipeSymbol: ((String) -> Void)?
    var onBackspace: (() -> Void)?
    var onSpace: (() -> Void)?
    var onReturn: (() -> Void)?
    var onToggleChinese: (() -> Void)?
    var onNextKeyboard: (() -> Void)?
    var onCandidateSelect: ((Int) -> Void)?

    private let candidateBar = UIScrollView()
    private let candidateStack = UIStackView()
    private let preeditLabel = UILabel()
    private let keysContainer = UIView()
    private var keyDefs: [KeyDef] = []
    private var nextKeyProbs: [Float] = Array(repeating: 1.0 / 26.0, count: 26)
    private var activeTouchStart: CGPoint = .zero
    private var activeTouchKey: KeyDef?
    private var chineseMode = true
    private weak var modeButton: UIButton?

    private let rows: [[(String, String)]] = [
        [("q","1"),("w","2"),("e","3"),("r","4"),("t","5"),("y","6"),("u","7"),("i","8"),("o","9"),("p","0")],
        [("a","@"),("s","#"),("d","$"),("f","%"),("g","&"),("h","*"),("j","("),("k",")"),("l","—")],
        [("z","，"),("x","。"),("c","？"),("v","！"),("b","："),("n","；"),("m","、")]
    ]

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = UIColor.secondarySystemBackground
        setupToolbar()
        addSubview(keysContainer)
        isMultipleTouchEnabled = false
    }

    required init?(coder: NSCoder) { fatalError() }

    private func setupToolbar() {
        preeditLabel.font = .monospacedSystemFont(ofSize: 12, weight: .medium)
        preeditLabel.textColor = .systemBlue
        addSubview(preeditLabel)

        candidateBar.showsHorizontalScrollIndicator = false
        candidateStack.axis = .horizontal
        candidateStack.spacing = 8
        candidateStack.alignment = .center
        candidateBar.addSubview(candidateStack)
        addSubview(candidateBar)
    }

    func updateNextKeyProbabilities(_ probs: [Float]) {
        if probs.count == 26 { nextKeyProbs = probs }
    }

    func updateMode(chinese: Bool) {
        chineseMode = chinese
        modeButton?.setTitle(chinese ? "中/英" : "EN/中", for: .normal)
    }

    func updateCandidates(preedit: String, candidates: [IOSCandidate]) {
        preeditLabel.text = preedit
        candidateStack.arrangedSubviews.forEach { $0.removeFromSuperview() }
        for (idx, item) in candidates.enumerated() {
            let btn = UIButton(type: .system)
            btn.setTitle(item.text, for: .normal)
            btn.titleLabel?.font = .systemFont(ofSize: 17, weight: idx == 0 ? .semibold : .regular)
            btn.setTitleColor(idx == 0 ? .white : .label, for: .normal)
            btn.backgroundColor = idx == 0 ? .systemBlue : .clear
            btn.layer.cornerRadius = 7
            btn.contentEdgeInsets = UIEdgeInsets(top: 4, left: 10, bottom: 4, right: 10)
            btn.tag = idx
            btn.addTarget(self, action: #selector(candidateTapped(_:)), for: .touchUpInside)
            candidateStack.addArrangedSubview(btn)
        }
        candidateStack.layoutIfNeeded()
        candidateBar.contentSize = CGSize(width: max(candidateStack.bounds.width + 16, bounds.width), height: 36)
    }

    @objc private func candidateTapped(_ sender: UIButton) {
        onCandidateSelect?(sender.tag)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let w = bounds.width
        preeditLabel.frame = CGRect(x: 10, y: 2, width: w - 20, height: 16)
        candidateBar.frame = CGRect(x: 0, y: 18, width: w, height: 36)
        candidateStack.frame = CGRect(x: 8, y: 0, width: candidateStack.systemLayoutSizeFitting(UIView.layoutFittingCompressedSize).width, height: 36)
        keysContainer.frame = CGRect(x: 0, y: 56, width: w, height: bounds.height - 56)
        rebuildKeys()
    }

    private func rebuildKeys() {
        keysContainer.subviews.forEach { $0.removeFromSuperview() }
        keyDefs.removeAll()
        let w = keysContainer.bounds.width
        let h = keysContainer.bounds.height
        guard w > 0, h > 0 else { return }

        let rowH = (h - 24) / 4
        let hGap: CGFloat = 5
        let vGap: CGFloat = 6
        let keyW = (w - hGap * 11) / 10

        for (rIdx, row) in rows.enumerated() {
            let y = CGFloat(rIdx) * (rowH + vGap) + 2
            let rowTotalW = CGFloat(row.count) * keyW + CGFloat(row.count - 1) * hGap
            let startX = (w - rowTotalW) / 2
            for (cIdx, pair) in row.enumerated() {
                let x = startX + CGFloat(cIdx) * (keyW + hGap)
                let rect = CGRect(x: x, y: y, width: keyW, height: rowH)
                let btn = makeKeyButton(primary: pair.0, swipe: pair.1, frame: rect)
                btn.isUserInteractionEnabled = false // handled by DAG hit-target resolver
                keysContainer.addSubview(btn)
                keyDefs.append(KeyDef(primary: pair.0, swipeUp: pair.1, frame: rect, button: btn, isLetter: true))
            }
        }

        // Backspace on row 3 right
        let bsY = 2 * (rowH + vGap) + 2
        let bsW = max(44, (w - (7 * keyW + 6 * hGap)) / 2 - 8)
        let bsBtn = makeActionButton(title: "⌫", frame: CGRect(x: w - bsW - 4, y: bsY, width: bsW, height: rowH))
        bsBtn.addTarget(self, action: #selector(backspaceTapped), for: .touchUpInside)
        keysContainer.addSubview(bsBtn)

        // Bottom control row: Globe | 中/英 | Space | Return
        let botY = 3 * (rowH + vGap) + 2
        let globeBtn = makeActionButton(title: "🌐", frame: CGRect(x: 4, y: botY, width: 46, height: rowH))
        globeBtn.addTarget(self, action: #selector(globeTapped), for: .touchUpInside)
        keysContainer.addSubview(globeBtn)

        let modeBtn = makeActionButton(title: chineseMode ? "中/英" : "EN/中", frame: CGRect(x: 55, y: botY, width: 58, height: rowH))
        modeBtn.addTarget(self, action: #selector(modeTapped), for: .touchUpInside)
        keysContainer.addSubview(modeBtn)
        self.modeButton = modeBtn

        let retW: CGFloat = 76
        let spX: CGFloat = 118
        let spW = max(60, w - spX - retW - 10)
        let spaceBtn = makeActionButton(title: "流光空格", frame: CGRect(x: spX, y: botY, width: spW, height: rowH))
        spaceBtn.backgroundColor = .systemBackground
        spaceBtn.addTarget(self, action: #selector(spaceTapped), for: .touchUpInside)
        keysContainer.addSubview(spaceBtn)

        let retBtn = makeActionButton(title: "完成", frame: CGRect(x: w - retW - 4, y: botY, width: retW, height: rowH))
        retBtn.backgroundColor = .systemBlue
        retBtn.setTitleColor(.white, for: .normal)
        retBtn.addTarget(self, action: #selector(returnTapped), for: .touchUpInside)
        keysContainer.addSubview(retBtn)
    }

    private func makeKeyButton(primary: String, swipe: String, frame: CGRect) -> UIButton {
        let btn = UIButton(type: .custom)
        btn.frame = frame
        btn.backgroundColor = .systemBackground
        btn.layer.cornerRadius = 6
        btn.layer.shadowColor = UIColor.black.cgColor
        btn.layer.shadowOpacity = 0.16
        btn.layer.shadowOffset = CGSize(width: 0, height: 1)
        btn.layer.shadowRadius = 0.5

        let mainLbl = UILabel(frame: CGRect(x: 0, y: 8, width: frame.width, height: frame.height - 10))
        mainLbl.text = primary
        mainLbl.textAlignment = .center
        mainLbl.font = .systemFont(ofSize: 20, weight: .regular)
        mainLbl.textColor = .label
        btn.addSubview(mainLbl)

        let subLbl = UILabel(frame: CGRect(x: 0, y: 2, width: frame.width, height: 11))
        subLbl.text = swipe
        subLbl.textAlignment = .center
        subLbl.font = .systemFont(ofSize: 9.5, weight: .medium)
        subLbl.textColor = .secondaryLabel
        btn.addSubview(subLbl)
        return btn
    }

    private func makeActionButton(title: String, frame: CGRect) -> UIButton {
        let btn = UIButton(type: .system)
        btn.frame = frame
        btn.setTitle(title, for: .normal)
        btn.titleLabel?.font = .systemFont(ofSize: 15, weight: .medium)
        btn.setTitleColor(.label, for: .normal)
        btn.backgroundColor = .systemGray4
        btn.layer.cornerRadius = 6
        return btn
    }

    /// DAG-Weighted Dynamic Touch Target Resolution:
    /// Shrinks effective Euclidean distance toward keys with high next-pinyin probability (e.g. a/e/i/o/u after "zh"),
    /// giving invisible fat-finger error tolerance without shifting visual keycaps.
    private func resolveLetterKey(at pt: CGPoint) -> KeyDef? {
        var best: KeyDef?
        var bestScore = CGFloat.greatestFiniteMagnitude
        for def in keyDefs {
            // Restrict to plausible touch radius around keycap
            let expanded = def.frame.insetBy(dx: -14, dy: -10)
            guard expanded.contains(pt) else { continue }
            let cx = def.frame.midX
            let cy = def.frame.midY
            let dist = hypot(pt.x - cx, pt.y - cy)
            var probBoost: CGFloat = 1.0
            if let ascii = def.primary.first?.asciiValue, ascii >= 97 && ascii <= 122 {
                let p = CGFloat(nextKeyProbs[Int(ascii - 97)])
                // Up to 32% virtual hitbox expansion for high-probability next pinyin letters
                probBoost = 1.0 + min(0.32, p * 1.4)
            }
            let weightedDist = dist / probBoost
            if weightedDist < bestScore {
                bestScore = weightedDist
                best = def
            }
        }
        return best
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let touch = touches.first else { return }
        let pt = touch.location(in: keysContainer)
        activeTouchStart = pt
        activeTouchKey = resolveLetterKey(at: pt)
        activeTouchKey?.button.backgroundColor = .systemGray5
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        defer {
            activeTouchKey?.button.backgroundColor = .systemBackground
            activeTouchKey = nil
        }
        guard let touch = touches.first, let key = activeTouchKey else { return }
        let endPt = touch.location(in: keysContainer)
        let dy = activeTouchStart.y - endPt.y
        if dy > 22.0 && !key.swipeUp.isEmpty {
            onSwipeSymbol?(key.swipeUp)
        } else {
            onCharacterTap?(key.primary)
        }
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        activeTouchKey?.button.backgroundColor = .systemBackground
        activeTouchKey = nil
    }

    @objc private func backspaceTapped() { onBackspace?() }
    @objc private func spaceTapped() { onSpace?() }
    @objc private func returnTapped() { onReturn?() }
    @objc private func modeTapped() { onToggleChinese?() }
    @objc private func globeTapped() { onNextKeyboard?() }
}
