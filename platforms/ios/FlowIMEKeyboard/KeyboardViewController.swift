import UIKit

final class KeyboardViewController: UIInputViewController {
    private let keyboardView = FlowKeyboardView()
    private var heightConstraint: NSLayoutConstraint?

    override func viewDidLoad() {
        super.viewDidLoad()
        keyboardView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(keyboardView)
        NSLayoutConstraint.activate([
            keyboardView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            keyboardView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            keyboardView.topAnchor.constraint(equalTo: view.topAnchor),
            keyboardView.bottomAnchor.constraint(equalTo: view.bottomAnchor),
        ])
        let hc = view.heightAnchor.constraint(equalToConstant: 268)
        hc.priority = .defaultHigh
        hc.isActive = true
        heightConstraint = hc

        bindCallbacks()
        keyboardView.updateMode(chinese: FlowEngineWrapper.shared.isChineseMode())
        keyboardView.updateNextKeyProbabilities(FlowEngineWrapper.shared.predictNextKeys())
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        FlowEngineWrapper.shared.flush()
    }

    private func bindCallbacks() {
        keyboardView.onCharacterTap = { [weak self] ch in
            self?.handleResponse(FlowEngineWrapper.shared.handleKey(code: FLOW_KEY_CHAR, text: ch))
        }
        keyboardView.onSwipeSymbol = { [weak self] sym in
            guard let self = self else { return }
            let committed = FlowEngineWrapper.shared.commitRaw()
            if let txt = committed.commitText, !txt.isEmpty {
                self.textDocumentProxy.insertText(txt)
            }
            self.textDocumentProxy.insertText(sym)
            self.keyboardView.updateCandidates(preedit: "", candidates: [])
            self.keyboardView.updateNextKeyProbabilities(FlowEngineWrapper.shared.predictNextKeys())
        }
        keyboardView.onBackspace = { [weak self] in
            guard let self = self else { return }
            let resp = FlowEngineWrapper.shared.handleKey(code: FLOW_KEY_BACKSPACE)
            if !resp.consumed {
                self.textDocumentProxy.deleteBackward()
            }
            self.handleResponse(resp)
        }
        keyboardView.onSpace = { [weak self] in
            guard let self = self else { return }
            let resp = FlowEngineWrapper.shared.handleKey(code: FLOW_KEY_SPACE)
            if !resp.consumed {
                self.textDocumentProxy.insertText(" ")
            }
            self.handleResponse(resp)
        }
        keyboardView.onReturn = { [weak self] in
            guard let self = self else { return }
            let resp = FlowEngineWrapper.shared.handleKey(code: FLOW_KEY_ENTER)
            if !resp.consumed {
                self.textDocumentProxy.insertText("\n")
            }
            self.handleResponse(resp)
        }
        keyboardView.onToggleChinese = { [weak self] in
            let next = !FlowEngineWrapper.shared.isChineseMode()
            FlowEngineWrapper.shared.setChineseMode(next)
            self?.keyboardView.updateMode(chinese: next)
            _ = FlowEngineWrapper.shared.reset()
            self?.keyboardView.updateCandidates(preedit: "", candidates: [])
        }
        keyboardView.onNextKeyboard = { [weak self] in
            self?.advanceToNextInputMode()
        }
        keyboardView.onCandidateSelect = { [weak self] idx in
            self?.handleResponse(FlowEngineWrapper.shared.selectCandidate(idx))
        }
    }

    private func handleResponse(_ resp: IOSResponse) {
        if let text = resp.commitText, !text.isEmpty {
            textDocumentProxy.insertText(text)
        }
        keyboardView.updateMode(chinese: resp.chineseMode)
        keyboardView.updateCandidates(preedit: resp.preeditDisplay, candidates: resp.candidates)
        keyboardView.updateNextKeyProbabilities(FlowEngineWrapper.shared.predictNextKeys())
    }
}
