import AVFoundation
import MetalKit
import UIKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {}

final class SceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?
    private var host: FlightController? { window?.rootViewController as? FlightController }

    func scene(
        _ scene: UIScene, willConnectTo session: UISceneSession,
        options connectionOptions: UIScene.ConnectionOptions
    ) {
        guard let scene = scene as? UIWindowScene else { return }
        let window = UIWindow(windowScene: scene)
        self.window = window
        window.rootViewController = FlightController()
        window.makeKeyAndVisible()
    }

    func sceneDidBecomeActive(_ scene: UIScene) { host?.activate() }
    func sceneWillResignActive(_ scene: UIScene) { host?.deactivate() }
    func sceneDidEnterBackground(_ scene: UIScene) { host?.freeTransientMemory() }
    func sceneDidDisconnect(_ scene: UIScene) {
        host?.deactivate()
        window = nil
    }
}

final class FlightController: UIViewController {
    private var surface: GameSurface?
    private var active = false
    private var playback = PlaybackRecovery()
    private let audio = AVAudioSession.sharedInstance()

    override var prefersStatusBarHidden: Bool { true }
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .bottom }

    override func loadView() {
        do {
            guard let device = MTLCreateSystemDefaultDevice() else { throw LaunchFailure.graphics }
            let directory: URL
            do {
                let files = FileManager.default
                let support = try files.url(
                    for: .applicationSupportDirectory, in: .userDomainMask,
                    appropriateFor: nil, create: true)
                var folder = support.appendingPathComponent("NemesisPact", isDirectory: true)
                #if DEBUG && targetEnvironment(simulator)
                    if let name = ProcessInfo.processInfo.environment["PACT_TEST_SESSION"],
                        let id = UUID(uuidString: name)
                    {
                        folder = files.temporaryDirectory.appendingPathComponent(id.uuidString, isDirectory: true)
                    }
                #endif
                directory = folder
                try files.createDirectory(at: directory, withIntermediateDirectories: true)
            } catch {
                throw LaunchFailure.storage
            }
            let language = Bundle.main.preferredLocalizations.first ?? "en"
            let address = Bundle.main.object(forInfoDictionaryKey: "PACTPrivacyPolicyURL") as? String
            guard let game = GameSession(directory: directory.path, language: language, policyAddress: address)
            else { throw LaunchFailure.game }
            let surface = try GameSurface(session: game, device: device)
            surface.onPlayerAction = { [weak self] in self?.playerAction() }
            self.surface = surface
            view = surface
            installObservers()
        } catch {
            let fallback = UIView()
            fallback.backgroundColor = UIColor(named: "LaunchInk") ?? .black
            let label = UILabel()
            label.font = .preferredFont(forTextStyle: .body)
            label.adjustsFontForContentSizeCategory = true
            label.numberOfLines = 0
            label.textAlignment = .center
            label.textColor = .white
            label.text = error.localizedDescription
            label.translatesAutoresizingMaskIntoConstraints = false
            fallback.addSubview(label)
            NSLayoutConstraint.activate([
                label.leadingAnchor.constraint(equalTo: fallback.safeAreaLayoutGuide.leadingAnchor, constant: 24),
                label.trailingAnchor.constraint(equalTo: fallback.safeAreaLayoutGuide.trailingAnchor, constant: -24),
                label.centerYAnchor.constraint(equalTo: fallback.centerYAnchor),
            ])
            view = fallback
        }
    }

    private func installObservers() {
        let center = NotificationCenter.default
        center.addObserver(
            self, selector: #selector(audioInterrupted(_:)),
            name: AVAudioSession.interruptionNotification, object: nil)
        center.addObserver(
            self, selector: #selector(audioReset(_:)),
            name: AVAudioSession.mediaServicesWereResetNotification, object: nil)
        center.addObserver(
            self, selector: #selector(routeChanged(_:)),
            name: AVAudioSession.routeChangeNotification, object: nil)
        center.addObserver(
            self, selector: #selector(thermalChanged(_:)),
            name: ProcessInfo.thermalStateDidChangeNotification, object: nil)
    }

    func activate() {
        loadViewIfNeeded()
        guard let surface, !active else { return }
        active = true
        surface.setAudioReady(false)
        UIApplication.shared.isIdleTimerDisabled = true
        surface.startFrames()
        activateAudio()
    }

    private func activateAudio() {
        guard active, playback.canActivate, let surface, surface.audioRequested else { return }
        do {
            // Ambient respects the mute switch. The hardware timing hints are optional.
            try audio.setCategory(.ambient, mode: .default)
            try? audio.setPreferredSampleRate(48_000)
            try? audio.setPreferredIOBufferDuration(0.010)
            try audio.setActive(true)
            playback.activated()
            surface.setAudioReady(true)
        } catch {
            // Don't let RemoteIO race the session or block the scene while activation fails.
            surface.setAudioReady(false)
            guard let delay = playback.failed() else { return }
            let ticket = playback.generation
            DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
                guard let self, self.playback.generation == ticket else { return }
                self.activateAudio()
            }
        }
    }

    private func playerAction() {
        guard active, let surface else { return }
        if !surface.audioRequested {
            let wasReady = playback.ready
            playback.invalidate()
            if wasReady {
                surface.setAudioReady(false)
                try? audio.setActive(false, options: .notifyOthersOnDeactivation)
            }
        } else if playback.playerRequested() {
            activateAudio()
        }
    }

    private func pauseForAudioLoss() {
        guard active, let surface else { return }
        surface.setAudioReady(false)
        // Suspend releases touches and pauses combat. Foreground restores only
        // rendering and input, even when no interruption-end notification follows.
        surface.stopFrames()
        surface.startFrames()
    }

    func deactivate() {
        guard active else { return }
        active = false
        playback.leaveScene()
        surface?.setAudioReady(false)
        surface?.stopFrames()
        UIApplication.shared.isIdleTimerDisabled = false
        try? audio.setActive(false, options: .notifyOthersOnDeactivation)
    }

    @objc private nonisolated func audioInterrupted(_ note: Notification) {
        guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
            let type = AVAudioSession.InterruptionType(rawValue: raw)
        else { return }
        let began = type == .began
        let options = note.userInfo?[AVAudioSessionInterruptionOptionKey] as? UInt ?? 0
        let mayResume = AVAudioSession.InterruptionOptions(rawValue: options).contains(.shouldResume)
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            if began {
                // A call may arrive just after sceneWillResignActive and never send an end.
                guard self.active else {
                    self.playback.disconnect()
                    return
                }
                self.playback.beginInterruption()
                self.pauseForAudioLoss()
            } else if self.playback.endInterruption(mayResume: mayResume) {
                self.activateAudio()
            }
        }
    }

    @objc private nonisolated func audioReset(_ note: Notification) {
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.playback.disconnect(mediaServicesReset: true)
            self.pauseForAudioLoss()
        }
    }

    @objc private nonisolated func routeChanged(_ note: Notification) {
        guard let raw = note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt,
            AVAudioSession.RouteChangeReason(rawValue: raw) == .oldDeviceUnavailable
        else { return }
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            let wasReady = self.playback.ready
            self.playback.disconnect()
            self.pauseForAudioLoss()
            if wasReady { try? self.audio.setActive(false, options: .notifyOthersOnDeactivation) }
        }
    }

    @objc private nonisolated func thermalChanged(_ note: Notification) {
        DispatchQueue.main.async { [weak self] in self?.surface?.updateResolution() }
    }

    func freeTransientMemory() { surface?.releaseBuffers() }
    override func didReceiveMemoryWarning() {
        super.didReceiveMemoryWarning()
        freeTransientMemory()
    }
}
