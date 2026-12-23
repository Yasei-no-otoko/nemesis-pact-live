import Foundation

/// Playback may be unavailable while the scene and controls remain usable.
/// Keep the transient gate independent of the pilot's saved volume controls.
struct PlaybackRecovery {
    private var interrupted = false
    private var waitingForPlayer = false
    private var retries = 0
    private(set) var ready = false
    private(set) var generation: UInt = 0

    var canActivate: Bool { !ready && !interrupted && !waitingForPlayer }

    mutating func invalidate() {
        generation &+= 1
        ready = false
        retries = 0
    }

    mutating func leaveScene() {
        invalidate()
        if interrupted { waitingForPlayer = true }
        interrupted = false
    }

    mutating func beginInterruption() {
        invalidate()
        interrupted = true
    }

    @discardableResult
    mutating func endInterruption(mayResume: Bool) -> Bool {
        guard interrupted else { return false }
        interrupted = false
        // A concurrent headphone disconnect always takes priority.
        if !mayResume { waitingForPlayer = true }
        return canActivate
    }

    mutating func disconnect(mediaServicesReset: Bool = false) {
        invalidate()
        if mediaServicesReset { interrupted = false }
        waitingForPlayer = true
    }

    mutating func playerRequested() -> Bool {
        guard !ready, !interrupted else { return false }
        if waitingForPlayer {
            invalidate()
            waitingForPlayer = false
        }
        return retries == 0
    }

    mutating func activated() {
        ready = true
        retries = 0
    }

    mutating func failed() -> TimeInterval? {
        let delays = [0.5, 1.5, 4.0]
        guard retries < delays.count else {
            waitingForPlayer = true
            return nil
        }
        defer { retries += 1 }
        return delays[retries]
    }
}

/// Coordinates are pixels for Metal, points for UIKit and normalized arena units for game input.
struct ArenaLayout: Equatable {
    let pixels: CGRect
    let points: CGRect

    init?(
        session: GameSession, bounds: CGSize, drawable: CGSize,
        left: CGFloat, top: CGFloat, right: CGFloat, bottom: CGFloat
    ) {
        guard bounds.width > 0, bounds.height > 0, drawable.width >= 1, drawable.height >= 1 else { return nil }
        let sx = drawable.width / bounds.width
        let sy = drawable.height / bounds.height
        let width = Int32(drawable.width)
        let height = Int32(drawable.height)
        let l = Int32(ceil(left * sx))
        let t = Int32(ceil(top * sy))
        let r = Int32(ceil(right * sx))
        let b = Int32(ceil(bottom * sy))
        guard width > l + r, height > t + b else { return nil }
        session.setSafeSize(width: width - l - r, height: height - t - b)
        let view = np_viewport(session.game, width, height, l, t, r, b)
        guard view.width > 0, view.height > 0 else { return nil }
        pixels = CGRect(
            x: CGFloat(view.x), y: CGFloat(view.y),
            width: CGFloat(view.width), height: CGFloat(view.height))
        points = CGRect(
            x: pixels.minX / sx, y: pixels.minY / sy,
            width: pixels.width / sx, height: pixels.height / sy)
    }

    func normalize(_ point: CGPoint) -> (Float, Float) {
        // Deliberately keep out-of-board X values. FlatInput accepts steering in the side gutters.
        (Float((point.x - points.minX) / points.width), Float((point.y - points.minY) / points.height))
    }

    func movesControls(from previous: ArenaLayout) -> Bool {
        // Render scale can change without moving a finger's intended target.
        // A safe-area change, including a 180-degree turn, can move the whole arena.
        abs(points.minX - previous.points.minX) > 1 || abs(points.minY - previous.points.minY) > 1
            || abs(points.width - previous.points.width) > 1 || abs(points.height - previous.points.height) > 1
    }

    func frame(of button: GameButton) -> CGRect {
        let rect = button.relativeFrame
        return CGRect(
            x: points.minX + rect.minX * points.width, y: points.minY + rect.minY * points.height,
            width: rect.width * points.width, height: rect.height * points.height)
    }
}

struct GameButton: Equatable {
    let index: UInt32
    let id: UInt32
    let label: String
    let selected: Bool
    let relativeFrame: CGRect
}

/// The Swift host owns one native game and its input router. UI and rendering use the same thread.
final class GameSession {
    let game: OpaquePointer
    let input: OpaquePointer
    // Native vertices are projected back into the fixed 1280 x 800 geometry buffer.
    // Input, accessibility and the viewport retain the full logical width, including side rails.
    static let geometry = SIMD2<Float>(1280, 800)
    private(set) var arena: SIMD2<Float>
    private var safeSize = SIMD2<Int32>(0, 0)
    private let policy: URL?
    private var label = [CChar](repeating: 0, count: 1024)

    static func policyURL(_ value: String?) -> URL? {
        guard let value, !value.contains(where: { $0.isWhitespace }),
            value.rangeOfCharacter(from: .controlCharacters) == nil,
            let components = URLComponents(string: value),
            components.scheme?.lowercased() == "https",
            let host = components.host, !host.isEmpty,
            components.user == nil, components.password == nil,
            (1...65535).contains(components.port ?? 443)
        else { return nil }
        return components.url
    }

    init?(directory: String, language: String, policyAddress: String? = nil) {
        guard let instance = pact_game_create() else { return nil }
        policy = Self.policyURL(policyAddress)
        pact_game_configure(instance, directory, language)
        pact_game_set_privacy_link_enabled(instance, policy != nil)
        guard let controls = np_input_create(instance) else {
            pact_game_destroy(instance)
            return nil
        }
        game = instance
        input = controls
        arena = SIMD2(Float(pact_game_width(instance)), Float(pact_game_height(instance)))
    }

    deinit {
        np_input_destroy(input)
        pact_game_destroy(game)
    }

    func takePrivacyRequest() -> URL? {
        pact_game_take_privacy_link_request(game) ? policy : nil
    }

    func setSafeSize(width: Int32, height: Int32) {
        let size = SIMD2(width, height)
        guard size != safeSize else { return }
        safeSize = size
        pact_game_set_display_size(game, width, height)
        arena = SIMD2(Float(pact_game_width(game)), Float(pact_game_height(game)))
    }

    func frame(seconds: Float) {
        pact_game_update(game, min(max(seconds, 0), 0.1))
        np_input_update(input)
    }

    func button(at index: UInt32) -> GameButton? {
        var x: Float = 0
        var y: Float = 0
        var w: Float = 0
        var h: Float = 0
        let size = UInt32(label.count)
        let id = pact_game_button_id(game, index)
        guard id != 0, pact_game_button(game, index, &x, &y, &w, &h, &label, size), w > 0, h > 0
        else { return nil }
        let rect = CGRect(
            x: CGFloat(x / arena.x), y: CGFloat(y / arena.y),
            width: CGFloat(w / arena.x), height: CGFloat(h / arena.y))
        return GameButton(
            index: index, id: id, label: String(cString: label),
            selected: pact_game_button_selected(game, index), relativeFrame: rect)
    }

    func buttons() -> [GameButton] {
        (0..<pact_game_button_count(game)).compactMap { button(at: $0) }
    }

    func activate(_ item: GameButton) -> Bool {
        // After a purchase the next relic can occupy the same row, id and hit box.
        // Cooldown text in combat changes independently of a button's identity.
        guard let current = button(at: item.index), current.id == item.id,
            current.relativeFrame == item.relativeFrame,
            pact_game_in_combat(game) || current.label == item.label
        else { return false }
        let x = Float(item.relativeFrame.midX)
        let y = Float(item.relativeFrame.midY)
        guard pact_game_is_button(game, x, y) else { return false }
        pact_game_event(game, "click", x, y)
        np_input_update(input)
        return true
    }
}
