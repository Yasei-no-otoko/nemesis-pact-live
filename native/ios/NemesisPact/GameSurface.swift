import GameController
import MetalKit
import QuartzCore
import UIKit

private final class AccessibleButton: UIAccessibilityElement {
    var action: (() -> Bool)?
    override func accessibilityActivate() -> Bool { action?() ?? false }
}

/// A single frame clock owns simulation, input, Metal submission and accessibility snapshots.
final class GameSurface: MTKView {
    private let session: GameSession
    private var renderer: MetalRenderer?
    private var lastFrame: CFTimeInterval?
    private var previousLayout: ArenaLayout?
    private var previousBounds: CGSize?
    private var touchIDs = [ObjectIdentifier: Int32]()
    private var controller: GCController?
    private var needsPadBaseline = true
    private var lastPad = NPPad()
    private var items: [GameButton] = []
    private var lastAccessibilityRead: CFTimeInterval = 0
    private var lastCombat = false
    var onPlayerAction: (() -> Void)?
    var audioRequested: Bool { pact_game_audio_requested(session.game) }

    func setAudioReady(_ ready: Bool) {
        if ready {
            pact_game_event(session.game, "audio-ready", 0, 0)
        } else {
            pact_game_event(session.game, "audio-lost", 0, 0)
        }
    }

    init(session: GameSession, device: MTLDevice) throws {
        self.session = session
        super.init(frame: .zero, device: device)
        isPaused = true
        enableSetNeedsDisplay = false
        isOpaque = true
        isMultipleTouchEnabled = true
        isAccessibilityElement = false
        accessibilityIdentifier = "arena"
        preferredFramesPerSecond = 60
        autoResizeDrawable = false
        renderer = try MetalRenderer(view: self)
    }

    @available(*, unavailable)
    required init(coder: NSCoder) { fatalError("GameSurface uses a programmatic initializer") }

    override func layoutSubviews() {
        super.layoutSubviews()
        if let previousBounds, previousBounds != bounds.size, !isPaused { controlsMoved() }
        previousBounds = bounds.size
        updateResolution()
    }

    private func controlsMoved() {
        touchIDs.removeAll()
        np_touches_cancel(session.input)
        guard pact_game_in_combat(session.game) else { return }
        // Keep the flight paused until the pilot has a chance to find both controls.
        np_input_suspend(session.input)
        pact_game_event(session.game, "foreground", 0, 0)
        needsPadBaseline = true
    }

    func updateResolution() {
        guard bounds.width > 0, bounds.height > 0 else { return }
        // Preserve the aspect ratio and retain UI sharpness. Limit the transient MSAA attachments
        // on large iPads and only reduce resolution under sustained thermal pressure.
        let thermal = ProcessInfo.processInfo.thermalState
        let hot = thermal == .serious || thermal == .critical
        let limit: CGFloat = hot ? 1600 : 2560
        preferredFramesPerSecond = hot ? 30 : 60
        let factor = min(max(1, traitCollection.displayScale), limit / max(bounds.width, bounds.height))
        let size = CGSize(
            width: max(1, (bounds.width * factor).rounded()),
            height: max(1, (bounds.height * factor).rounded()))
        if drawableSize != size { drawableSize = size }
    }

    private func layoutForArena() -> ArenaLayout? {
        let insets = safeAreaInsets
        return ArenaLayout(
            session: session, bounds: bounds.size, drawable: drawableSize,
            left: insets.left, top: insets.top, right: insets.right, bottom: insets.bottom)
    }

    func startFrames() {
        updateResolution()
        lastFrame = nil
        lastAccessibilityRead = 0
        needsPadBaseline = true
        pact_game_event(session.game, "foreground", 0, 0)
        isPaused = false
    }

    func stopFrames() {
        isPaused = true
        touchIDs.removeAll()
        np_input_suspend(session.input)
        lastFrame = nil
    }

    func releaseBuffers() {
        renderer?.releaseUnusedBuffers()
        if isPaused { releaseDrawables() }
    }

    override func draw(_ rect: CGRect) {
        guard !isPaused, window != nil, let layout = layoutForArena() else { return }
        if layout != previousLayout {
            if let previousLayout, layout.movesControls(from: previousLayout) { controlsMoved() }
            previousLayout = layout
            lastAccessibilityRead = 0
            items = []
            accessibilityElements = []
        }
        let now = CACurrentMediaTime()
        sampleController()
        session.frame(seconds: Float(now - (lastFrame ?? now)))
        // The optional link opens through the OS only after an explicit in-game action.
        if let url = session.takePrivacyRequest() {
            UIApplication.shared.open(url)
        }
        lastFrame = now
        renderer?.draw(session, in: self, layout: layout)
        let combat = pact_game_in_combat(session.game)
        if lastCombat && !combat {
            touchIDs.removeAll()
            np_touches_cancel(session.input)
        }
        if combat != lastCombat || lastAccessibilityRead == 0 || now - lastAccessibilityRead >= 0.2 {
            updateAccessibility(layout: layout, combat: combat)
            lastCombat = combat
            lastAccessibilityRead = now
        }
    }

    private func sampleController() {
        if let existing = controller, !GCController.controllers().contains(where: { $0 === existing }) {
            controller = nil
            np_pad_disconnected(session.input)
            // FlatInput pauses the flight when the active controller disconnects.
            // The scene is still in the foreground and menu audio can continue.
            pact_game_event(session.game, "foreground", 0, 0)
        }
        if controller == nil {
            controller = GCController.controllers().first { $0.extendedGamepad != nil }
            needsPadBaseline = true
        }
        guard let pad = controller?.extendedGamepad else { return }
        var state = NPPad()
        state.lx = pad.leftThumbstick.xAxis.value
        state.ly = -pad.leftThumbstick.yAxis.value
        state.rx = pad.rightThumbstick.xAxis.value
        state.ry = -pad.rightThumbstick.yAxis.value
        state.up = pad.dpad.up.isPressed
        state.down = pad.dpad.down.isPressed
        state.left = pad.dpad.left.isPressed
        state.right = pad.dpad.right.isPressed
        state.a = pad.buttonA.isPressed
        state.b = pad.buttonB.isPressed
        state.x = pad.buttonX.isPressed
        state.y = pad.buttonY.isPressed
        state.lb = pad.leftShoulder.isPressed
        state.start = pad.buttonMenu.isPressed
        let pressed = !needsPadBaseline && ((state.a && !lastPad.a) || (state.start && !lastPad.start))
        lastPad = state
        np_pad_sample(session.input, state, needsPadBaseline)
        needsPadBaseline = false
        if pressed { onPlayerAction?() }
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard !isPaused, let layout = layoutForArena() else { return }
        let wasCombat = pact_game_in_combat(session.game)
        // Two thumbs landing simultaneously on a menu must not select and sign in one event.
        guard wasCombat || touchIDs.isEmpty else { return }
        for touch in touches.sorted(by: { $0.timestamp < $1.timestamp }) {
            let point = touch.location(in: self)
            guard safeAreaLayoutGuide.layoutFrame.contains(point) else { continue }
            let (u, v) = layout.normalize(point)
            guard let finger = (Int32(0)..<Int32(16)).first(where: { !touchIDs.values.contains($0) })
            else { break }
            touchIDs[ObjectIdentifier(touch)] = finger
            let pressed = pact_game_is_button(session.game, u, v)
            np_touch_began(session.input, finger, u, v)
            if pressed { onPlayerAction?() }
            lastAccessibilityRead = 0
            if !wasCombat || !pact_game_in_combat(session.game) { break }
        }
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard !isPaused, let layout = layoutForArena() else { return }
        for touch in touches {
            guard let finger = touchIDs[ObjectIdentifier(touch)] else { continue }
            let (u, v) = layout.normalize(touch.location(in: self))
            np_touch_moved(session.input, finger, u, v)
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        for touch in touches {
            if let finger = touchIDs.removeValue(forKey: ObjectIdentifier(touch)) {
                np_touch_ended(session.input, finger)
            }
        }
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        touchesEnded(touches, with: event)
    }

    override func accessibilityPerformEscape() -> Bool {
        guard !isPaused else { return false }
        pact_game_event(session.game, "back", 0, 0)
        np_input_update(session.input)
        lastAccessibilityRead = 0
        return true
    }

    private func updateAccessibility(layout: ArenaLayout, combat: Bool) {
        let next = session.buttons()
        guard next != items else { return }
        let controls = accessibilityElements as? [AccessibleButton] ?? []
        let structureChanged = items.map { $0.id } != next.map { $0.id }
        let result = next.enumerated().map { offset, item -> AccessibleButton in
            // Reuse combat actions across cooldowns, and isolate replaced shop rows
            // from VoiceOver activations that still refer to the old item.
            let reusable =
                !structureChanged && controls.indices.contains(offset)
                && (combat || items[offset].label == item.label)
            let element =
                reusable
                ? controls[offset] : AccessibleButton(accessibilityContainer: self)
            element.isAccessibilityElement = true
            element.accessibilityTraits = item.selected ? [.button, .selected] : .button
            element.accessibilityLabel = item.label
            let japanese = item.label.unicodeScalars.contains {
                (0x3040...0x30FF).contains($0.value) || (0x3400...0x9FFF).contains($0.value)
            }
            element.accessibilityLanguage = japanese ? "ja-JP" : "en-US"
            element.accessibilityIdentifier = "pact-action-" + String(item.id)
            element.accessibilityFrameInContainerSpace = layout.frame(of: item)
            element.action = { [weak self] in
                guard let self, !self.isPaused else { return false }
                self.lastAccessibilityRead = 0
                guard self.session.activate(item) else { return false }
                self.onPlayerAction?()
                return true
            }
            return element
        }
        items = next
        accessibilityElements = result
        if UIAccessibility.isVoiceOverRunning && structureChanged && !combat {
            UIAccessibility.post(notification: .screenChanged, argument: result.first)
        }
    }
}
