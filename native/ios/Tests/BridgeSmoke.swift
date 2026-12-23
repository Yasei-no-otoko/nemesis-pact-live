import Foundation

/// Portable integration test. Uses the same Swift session and C++ bridge as the app.
@main
struct BridgeSmoke {
    static func main() throws {
        inspectPlaybackRecovery()
        for value in [
            nil, "", "http://example.invalid", "https:/", "file:///tmp", "app:open",
            "https://user:secret@example.invalid", "https://white space.invalid",
            "https://example.invalid:0", "https://example.invalid:70000", "https://example.invalid/\u{7}",
        ] {
            precondition(GameSession.policyURL(value) == nil)
        }
        precondition(GameSession.policyURL("https://example.invalid/policy") != nil)
        let files = FileManager.default
        let directory = files.temporaryDirectory.appendingPathComponent("pact-" + UUID().uuidString)
        try files.createDirectory(at: directory, withIntermediateDirectories: false)
        defer { try? files.removeItem(at: directory) }

        // Silence the desktop audio backend. Never read or write an actual player's save.
        try "0 0 1 1 0 1 1 1\n".write(
            to: directory.appendingPathComponent("pilot-v1.txt"),
            atomically: true, encoding: .utf8)
        try inspectGame(directory: directory)
        try inspectRecovery(directory: directory)
        try inspectSoundRoom(directory: directory)
        try inspectTrialsAndDrill(directory: directory)
        try inspectMirrored(directory: directory.appendingPathComponent("mirrored"))
        print("PASS — first touch after gamepad use honors displayed actions on both thumb layouts")
        try inspectPrivacy(directory: directory)
        let restored = try open(directory, language: "ja-JP")
        try press("Continue expedition", in: restored, prefix: true)
        precondition(pact_game_in_combat(restored.game))
        try requireButton("Parry", in: restored, prefix: true)
        print("PASS — 9 layouts, both thumb rails, EN/JA, multi-touch, pad, pause, save and opt-in privacy link")
    }

    private static func inspectPlaybackRecovery() {
        var playback = PlaybackRecovery()
        precondition(playback.canActivate)
        let first = playback.generation
        precondition(playback.failed() == 0.5)
        playback.beginInterruption()
        precondition(playback.generation != first && !playback.canActivate)
        playback.disconnect()
        precondition(!playback.playerRequested())
        playback.endInterruption(mayResume: true)
        precondition(!playback.canActivate, "unplug during an interruption must keep speakers quiet")
        precondition(playback.playerRequested() && playback.canActivate)
        playback.activated()
        precondition(!playback.canActivate)
        playback.beginInterruption()
        playback.endInterruption(mayResume: false)
        precondition(!playback.canActivate)
        playback.leaveScene()
        precondition(playback.playerRequested())
        playback.beginInterruption()
        playback.leaveScene() // Some interruptions never deliver an end notification.
        precondition(playback.playerRequested())
        for delay in [0.5, 1.5, 4.0] { precondition(playback.failed() == delay) }
        precondition(playback.failed() == nil && !playback.canActivate)
        precondition(playback.playerRequested() && playback.failed() == 0.5)
        playback.beginInterruption()
        playback.endInterruption(mayResume: true)
        precondition(playback.canActivate)
        print("PASS — playback retry limits, stale callbacks and manual recovery after unplug")
    }

    private static func inspectSoundRoom(directory: URL) throws {
        // The muted test pilot keeps the host silent. This exercises UI and
        // input routing through the app's C boundary, independent of RemoteIO.
        let files = ["expedition-v1.sav", "expedition-v1.bak"].map { directory.appendingPathComponent($0) }
        let before = try files.map { try Data(contentsOf: $0) }
        let session = try open(directory, language: "en")
        try press("Continue expedition", in: session, prefix: true)
        try press("Pause", in: session)
        try press("Settings", in: session)
        touch(try requireButton("Sound room", in: session), in: session)
        try requireButton("Sound / Off", in: session)
        let title = try requireButton("Next track", in: session, prefix: true)
        try press("Previous track", in: session)
        precondition(!session.activate(title), "stale track element changed a different selection")
        try press("Next track", in: session, prefix: true)
        var tracks = Set<String>()
        var bosses = 0
        for _ in 0..<17 {
            let track = try requireButton("Next track", in: session, prefix: true)
            tracks.insert(track.label)
            if session.buttons().contains(where: { $0.label.hasPrefix("1 / 4") }) {
                bosses += 1
                for phase in 1...4 {
                    let version = try requireButton("\(phase) / 4", in: session, prefix: true)
                    precondition(version.label.contains(phase == 4 ? "Parley" : "Boss phase \(phase)"))
                    touch(version, in: session)
                }
                try requireButton("1 / 4", in: session, prefix: true)
            }
            touch(track, in: session)
        }
        precondition(tracks.count == 17 && bosses == 6)
        try requireButton(title.label, in: session)
        try press("BGM / On", in: session)
        try requireButton("BGM / Off", in: session)
        var effects = Set<String>()
        for _ in 0..<17 {
            let play = try requireButton("Play sound", in: session, prefix: true)
            effects.insert(play.label)
            touch(play, in: session)
            try press("Next effect", in: session)
        }
        precondition(effects.count == 17)
        try press("Play sound", in: session, prefix: true)
        np_input_suspend(session.input)
        pact_game_event(session.game, "foreground", 0, 0)
        session.frame(seconds: 0)
        try press("BGM / Off", in: session)
        try press("Back", in: session)
        try requireButton("Sound room", in: session)
        try requireButton("Sound / Off", in: session)
        try press("Back", in: session)
        try requireButton("Resume", in: session)
        precondition(!pact_game_in_combat(session.game))
        try press("Return to title with save", in: session)
        try requireButton("Continue expedition", in: session, prefix: true)
        let after = try files.map { try Data(contentsOf: $0) }
        precondition(before == after, "sound room changed an expedition")
        print("PASS — sound room UI, 17 tracks, 6 × 4 arrangements, 17 effects, interruption and paused return")
    }

    private static func inspectRecovery(directory: URL) throws {
        let copy = directory.appendingPathComponent("recovery")
        try FileManager.default.createDirectory(at: copy, withIntermediateDirectories: false)
        let primary = copy.appendingPathComponent("pilot-v1.txt")
        let mirror = copy.appendingPathComponent("pilot-v1.bak")
        let intact = try Data(contentsOf: directory.appendingPathComponent("pilot-v1.bak"))
        try intact.prefix(8).write(to: primary)
        try intact.write(to: mirror)
        let restored = try open(copy, language: "ja")
        try press("Settings", in: restored)
        try requireButton("Text size / Large", in: restored)
        try requireButton("Sound / Off", in: restored)
        try press("Effects / Full", in: restored)
        let written = try Data(contentsOf: primary)
        let backup = try Data(contentsOf: mirror)
        precondition(written == backup && written != intact && written.count > 8)
        print("PASS — mirrored settings recovered after a truncated profile and saved again")
    }

    private static func inspectTrialsAndDrill(directory: URL) throws {
        // Use a real expedition from inspectGame. Launch every combination via the same
        // accessibility API as VoiceOver, then verify neither checkpoint file changed.
        let files = ["expedition-v1.sav", "expedition-v1.bak"].map { directory.appendingPathComponent($0) }
        let before = try files.map { try Data(contentsOf: $0) }
        let session = try open(directory, language: "en")
        session.setSafeSize(width: 2268, height: 1056)
        try press("日本語", in: session)
        try press("契約試練", in: session)
        try press("02 / 聖歌隊", in: session, prefix: true)
        try checkSelected("02 / 聖歌隊", in: session)
        try press("契約を選ぶ", in: session)
        try press("聖域 /", in: session, prefix: true)
        try checkSelected("聖域 /", in: session)
        try press("ボス選択へ", in: session)
        try press("戻る", in: session)
        try press("English", in: session)
        try press("Pact trials", in: session)
        for number in 1...6 {
            let boss = "0\(number) / "
            try press(boss, in: session, prefix: true)
            try checkSelected(boss, in: session)
            for slot in 0..<3 {
                try press("Choose a pact", in: session)
                let offers = Array(session.buttons().prefix(3))
                precondition(Set(offers.map { $0.id }).count == 3)
                precondition(Set(offers.map { $0.label }).count == 3)
                let offer = offers[slot]
                touch(offer, in: session)
                try checkSelected(offer.label, in: session)
                try press("Sign & enter combat", in: session)
                precondition(pact_game_in_combat(session.game))
                precondition(!session.activate(offer), "stale pact button in flight")
                try requireButton("Break pact", in: session)
                try press("Pause", in: session)
                precondition(!session.buttons().contains { $0.label == "Return to title with save" })
                try press("End run", in: session)
                try press("End run", in: session)
                try checkSelected(boss, in: session)
            }
        }
        try press("Back", in: session)
        try press("Campaign & training", in: session)
        try press("Training", in: session)
        precondition(!session.buttons().contains { $0.label == "Break pact" })
        for _ in 0..<180 { session.frame(seconds: 0.1) }
        precondition(pact_game_in_combat(session.game))
        try press("Dash / Ready", in: session)
        let dash = try requireButton("Dash /", in: session, prefix: true)
        precondition(dash.label != "Dash / Ready")
        try press("Pause", in: session)
        try press("End run", in: session)
        try press("End run", in: session)
        try requireButton("Continue expedition", in: session, prefix: true)
        let after = try files.map { try Data(contentsOf: $0) }
        precondition(before == after, "a trial or training changed the expedition")
        print("PASS — 18 trial launches, selected boss and pact in EN/JA, training, both checkpoints intact")
    }

    private static func checkSelected(_ prefix: String, in session: GameSession) throws {
        let selected = session.buttons().filter { $0.selected }
        guard selected.count == 1 && selected[0].label.hasPrefix(prefix)
        else { throw Failure("Expected one selection starting with \(prefix), got \(selected)") }
    }

    private static func inspectGame(directory: URL) throws {
        let session = try open(directory, language: "en")
        precondition(session.arena == SIMD2(1280, 800))
        precondition(MemoryLayout<PactVertex>.stride == 16)
        precondition(session.takePrivacyRequest() == nil)
        let initial = try requireButton("First contact", in: session)
        try checkLayouts(session)
        try press("日本語", in: session)
        try requireButton("初めての交渉", in: session)
        try press("設定", in: session)
        try press("サウンドルーム", in: session)
        try press("次の曲", in: session, prefix: true)
        try press("次の効果音", in: session)
        try press("試聴する", in: session, prefix: true)
        pact_game_event(session.game, "back", 0, 0)
        session.frame(seconds: 0)
        try requireButton("サウンドルーム", in: session)
        try press("戻る", in: session)
        try press("English", in: session)
        try press("Settings", in: session)
        precondition(!session.activate(initial), "stale title element activated on settings screen")
        try press("Privacy & credits", in: session)
        precondition(!session.buttons().contains { $0.label == "Open privacy policy in browser" })
        try press("Credits", in: session)
        try press("Back", in: session)
        try press("Back", in: session)
        let standard = try requireButton("Text size / Standard", in: session)
        try press("Text size / Standard", in: session)
        precondition(!session.activate(standard), "stale settings button reversed a selection")
        try requireButton("Text size / Large", in: session)
        try press("Back", in: session)

        let campaign = try requireButton("Campaign & training", in: session)
        touch(campaign, in: session)
        try press("Launch", in: session)
        try press("Relics & repair", in: session)
        let rows = session.buttons()
        // Recreate an old first-row VoiceOver element after the shop list has shifted.
        // Prices and inventory vary by expedition. No actual purchase is required.
        let replaced = GameButton(
            index: rows[0].index, id: rows[0].id, label: rows[1].label,
            selected: rows[0].selected, relativeFrame: rows[0].relativeFrame)
        precondition(!session.activate(replaced), "purchased an unintended relic")
        try press("Back", in: session)
        try press("Enter this route", in: session)
        let sign = try requireButton("Sign & enter combat", in: session)
        touch(sign, in: session)
        precondition(pact_game_in_combat(session.game))
        try checkCombatControls(session, mirrored: false)
        np_touch_began(session.input, 0, -0.07, 0.43)
        np_touch_moved(session.input, 0, 0.25, 0.55)
        np_touch_began(session.input, 1, 0.75, 0.35)
        np_touch_moved(session.input, 1, 0.72, 0.34)
        for _ in 0..<8 { session.frame(seconds: 1 / 60) }
        np_touches_cancel(session.input)
        inspectVertices(session)
        precondition(!pact_game_audio_requested(session.game))
        pact_game_event(session.game, "audio-lost", 0, 0)
        np_input_suspend(session.input)
        pact_game_event(session.game, "foreground", 0, 0)
        session.frame(seconds: 0)
        precondition(!pact_game_in_combat(session.game))
        try requireButton("Resume", in: session)
        pact_game_event(session.game, "audio-ready", 0, 0)
        session.frame(seconds: 0)
        precondition(!pact_game_audio_requested(session.game) && !pact_game_in_combat(session.game))
        try press("Resume", in: session)
        var pad = NPPad()
        pad.start = true
        np_pad_sample(session.input, pad, true)
        np_pad_sample(session.input, pad, false)
        precondition(pact_game_in_combat(session.game), "held button should not fire on connection")
        np_pad_sample(session.input, NPPad(), false)
        np_pad_sample(session.input, pad, false)
        try requireButton("Resume", in: session)
        np_pad_disconnected(session.input)
        try press("Return to title with save", in: session)
        try requireButton("Continue expedition", in: session, prefix: true)
    }

    private static func inspectMirrored(directory: URL) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        // The Windows settings screen uses the same save flag, but only mobile offers a hand switch.
        try "0 0 1 1 0 1 1 1\nP2 8 7 8 1 0 0 1\n".write(
            to: directory.appendingPathComponent("pilot-v1.txt"), atomically: true, encoding: .utf8)
        let session = try open(directory, language: "en")
        try press("Campaign & training", in: session)
        try press("Training", in: session)
        try checkCombatControls(session, mirrored: true)
    }

    private static func checkCombatControls(_ session: GameSession, mirrored: Bool) throws {
        precondition(pact_game_left_handed(session.game) == mirrored)
        var old: GameButton?
        for width in [1280, 1574, 1576, 2368, 1626] {
            let size = CGSize(width: width, height: 800)
            let layout = ArenaLayout(
                session: session, bounds: size, drawable: size,
                left: 0, top: 0, right: 0, bottom: 0)!
            precondition(session.arena.x == Float(width))
            let side = CGFloat(width - 1280) / 2
            for name in ["Parry", "Dash", "Nova"] {
                let button = try requireButton(name, in: session, prefix: true)
                let frame = layout.frame(of: button)
                let (u, v) = layout.normalize(CGPoint(x: frame.midX, y: frame.midY))
                precondition(pact_game_is_button(session.game, u, v))
                precondition(layout.points.contains(frame))
                if side >= 148 {
                    precondition(mirrored ? frame.maxX < side : frame.minX > side + 1280)
                } else {
                    precondition(frame.minX >= side && frame.maxX <= side + 1280)
                }
            }
            if let old { precondition(!session.activate(old), "stale element after rotation") }
            old = try requireButton("Parry", in: session, prefix: true)
        }
        try checkFirstTouchAfterPad(session)
        // Keep steering with one thumb while using a combat action with the other.
        let x: Float = mirrored ? 0.95 : 0.05
        np_touch_began(session.input, 1, x, 0.52)
        np_touch_moved(session.input, 1, x + (mirrored ? -0.07 : 0.07), 0.45)
        let parry = try requireButton("Parry / Ready", in: session)
        touch(parry, in: session)
        np_touch_ended(session.input, 1)
        let cooldown = try requireButton("Parry", in: session, prefix: true)
        precondition(cooldown.label != parry.label, "rail tap did not trigger a parry")
        precondition(cooldown.id == parry.id, "cooldown lost the accessibility identity")
    }

    private static func checkFirstTouchAfterPad(_ session: GameSession) throws {
        func useController() {
            var pad = NPPad()
            pad.lx = 0.7
            np_pad_sample(session.input, NPPad(), true)
            np_pad_sample(session.input, pad, false)
            np_pad_sample(session.input, NPPad(), false)
            session.frame(seconds: 1 / 60)
        }
        let rail = try requireButton("Dash / Ready", in: session)
        useController()
        let visible = try requireButton("Dash / Ready", in: session)
        precondition(visible.relativeFrame != rail.relativeFrame)
        let x = Float(rail.relativeFrame.midX)
        let y = Float(rail.relativeFrame.midY)
        precondition(!pact_game_is_button(session.game, x, y))
        // This position is empty until the layout changes during the first touch.
        touch(rail, in: session)
        try requireButton("Dash / Ready", in: session)
        useController()
        touch(visible, in: session)
        let activated = try requireButton("Dash /", in: session, prefix: true)
        precondition(activated.relativeFrame == rail.relativeFrame, "touch layout did not return")
        precondition(activated.label != visible.label, "first tap on the visible gamepad action was lost")
    }

    private static func inspectPrivacy(directory: URL) throws {
        let address = "https://example.invalid/privacy"
        guard let session = GameSession(directory: directory.path, language: "en", policyAddress: address)
        else { throw Failure("Cannot open privacy test") }
        try press("Settings", in: session)
        try press("Privacy & credits", in: session)
        precondition(session.takePrivacyRequest() == nil)
        try press("Open privacy policy in browser", in: session)
        precondition(session.takePrivacyRequest()?.absoluteString == address)
        precondition(session.takePrivacyRequest() == nil)
    }

    private static func checkLayouts(_ session: GameSession) throws {
        let sizes: [(CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat)] = [
            (667, 375, 2, 0, 0, 0, 0),  // Home button iPhone
            (844, 390, 3, 47, 0, 47, 21),  // Landscape phone
            (932, 430, 2.74, 59, 0, 59, 21),  // Resolution ceiling
            (932, 430, 1.71, 0, 0, 59, 21),  // Thermal downscale
            (932, 430, 1.71, 59, 0, 0, 21),  // 180 degree rotation
            (1200, 360, 2, 0, 0, 0, 20),  // Ultra-wide display, capped to 2368
            (1366, 1024, 1.87, 0, 24, 0, 20),  // Landscape tablet
            (1024, 1366, 1.87, 0, 24, 0, 20),  // Portrait tablet
            (380, 937, 2, 0, 21, 0, 21),  // Narrow window
        ]
        for (w, h, scale, left, top, right, bottom) in sizes {
            let drawable = CGSize(width: (w * scale).rounded(), height: (h * scale).rounded())
            let layout = ArenaLayout(
                session: session, bounds: CGSize(width: w, height: h),
                drawable: drawable, left: left, top: top, right: right, bottom: bottom)!
            let button = try requireButton("First contact", in: session)
            let ratio = CGFloat(session.arena.x / session.arena.y)
            let expected = 800 * (w - left - right) / (h - top - bottom)
            precondition((1280...2368).contains(session.arena.x) && session.arena.y == 800)
            precondition(abs(CGFloat(session.arena.x) - min(2368, max(1280, expected))) <= 5)
            precondition(GameSession.geometry == SIMD2(1280, 800))
            precondition(layout.points.minX >= left - 0.001 && layout.points.minY >= top - 0.001)
            precondition(layout.points.maxX <= w - right + 0.001 && layout.points.maxY <= h - bottom + 0.001)
            precondition(abs(layout.pixels.width - ratio * layout.pixels.height) <= 1.6)
            let rect = layout.frame(of: button)
            let (u, v) = layout.normalize(CGPoint(x: rect.midX, y: rect.midY))
            precondition(abs(u - Float(button.relativeFrame.midX)) < 0.00001)
            precondition(abs(v - Float(button.relativeFrame.midY)) < 0.00001)
            precondition(pact_game_is_button(session.game, u, v))
            if rect.height < 40 {
                let near = CGPoint(x: rect.midX, y: rect.minY - 1)
                let (tx, ty) = layout.normalize(near)
                precondition(pact_game_is_button(session.game, tx, ty))
            }
            let (side, _) = layout.normalize(CGPoint(x: layout.points.minX - 1, y: layout.points.midY))
            precondition(side < 0 && !pact_game_is_button(session.game, side, 0.5))
        }
        precondition(
            ArenaLayout(
                session: session, bounds: .zero, drawable: .zero,
                left: 0, top: 0, right: 0, bottom: 0) == nil)
        func landscape(scale: CGFloat, rotated: Bool = false) -> ArenaLayout {
            let size = CGSize(width: 932, height: 430)
            let texture = CGSize(width: (932 * scale).rounded(), height: (430 * scale).rounded())
            return ArenaLayout(
                session: session, bounds: size, drawable: texture,
                left: rotated ? 59 : 0, top: 0, right: rotated ? 0 : 59, bottom: 21)!
        }
        let full = landscape(scale: 2.74)
        let thermal = landscape(scale: 1.71)
        let rotated = landscape(scale: 1.71, rotated: true)
        precondition(!thermal.movesControls(from: full), "render scale alone paused combat")
        precondition(rotated.movesControls(from: thermal), "rotation moved targets during combat")
    }

    private static func inspectVertices(_ session: GameSession) {
        var count: UInt32 = 0
        let start = pact_game_vertices(session.game, &count)!
        precondition(count > 0 && count % 3 == 0)
        var world = 0
        var interface = 0
        for vertex in UnsafeBufferPointer(start: start, count: Int(count)) {
            precondition(vertex.x.isFinite && vertex.y.isFinite && vertex.z.isFinite)
            if vertex.z < -4000 { interface += 1 } else { world += 1 }
        }
        precondition(interface > 0 && world > 0)
        print("Geometry — \(world) world and \(interface) interface vertices")
    }

    private static func open(_ directory: URL, language: String) throws -> GameSession {
        guard let session = GameSession(directory: directory.path, language: language)
        else { throw Failure("Could not open isolated save directory") }
        session.frame(seconds: 0)
        return session
    }

    @discardableResult
    private static func requireButton(
        _ label: String, in session: GameSession,
        prefix: Bool = false
    ) throws -> GameButton {
        let buttons = session.buttons()
        guard let item = buttons.first(where: { prefix ? $0.label.hasPrefix(label) : $0.label == label })
        else { throw Failure("Missing \(label) in \(buttons.map { $0.label })") }
        return item
    }

    // Non-interactive runs must also let a newly displayed choice settle
    // before signing a pact, spending credits or ending a saved flight.
    private static func viewMenu(in session: GameSession) {
        if !pact_game_in_combat(session.game) {
            for _ in 0..<3 { session.frame(seconds: 0.1) }
        }
    }

    private static func press(_ label: String, in session: GameSession, prefix: Bool = false) throws {
        viewMenu(in: session)
        let item = try requireButton(label, in: session, prefix: prefix)
        guard session.activate(item) else { throw Failure("Cannot activate \(label)") }
        session.frame(seconds: 1 / 60)
    }

    private static func touch(_ item: GameButton, in session: GameSession) {
        viewMenu(in: session)
        np_touch_began(session.input, 4, Float(item.relativeFrame.midX), Float(item.relativeFrame.midY))
        np_touch_ended(session.input, 4)
        session.frame(seconds: 1 / 60)
    }

    private struct Failure: Error, CustomStringConvertible {
        let description: String
        init(_ description: String) { self.description = description }
    }
}
