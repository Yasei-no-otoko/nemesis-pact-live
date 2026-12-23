import UIKit
import XCTest

/// The debug simulator app accepts only an isolated UUID for its save directory.
final class NemesisPactUITests: XCTestCase {
    @MainActor
    private func launch(japanese: Bool = false) throws -> XCUIApplication {
        #if targetEnvironment(simulator)
            continueAfterFailure = false
            let app = XCUIApplication()
            app.launchEnvironment["PACT_TEST_SESSION"] = UUID().uuidString
            app.launchArguments = [
                "-AppleLanguages", japanese ? "(ja)" : "(en)",
                "-AppleLocale", japanese ? "ja_JP" : "en_US",
            ]
            XCUIDevice.shared.orientation = .landscapeLeft
            app.launch()
            return app
        #else
            throw XCTSkip("These UI tests require a simulator so that player saves are isolated.")
        #endif
    }

    @MainActor
    private func button(
        _ label: String, in app: XCUIApplication, prefix: Bool = false,
        file: StaticString = #filePath, line: UInt = #line
    ) -> XCUIElement {
        let query = NSPredicate(format: prefix ? "label BEGINSWITH %@" : "label == %@", label)
        let control = app.buttons.matching(query).firstMatch
        XCTAssertTrue(control.waitForExistence(timeout: 8), "Missing \(label)", file: file, line: line)
        XCTAssertTrue(control.isHittable, "Out of reach: \(label)", file: file, line: line)
        return control
    }

    @MainActor
    private func capture(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }

    @MainActor
    func testLanguageAndOrientation() throws {
        let app = try launch()
        button("日本語", in: app).tap()
        _ = button("初めての交渉", in: app)
        capture("Japanese title")
        XCUIDevice.shared.orientation = .landscapeRight
        button("English", in: app).tap()
        button("Settings", in: app).tap()
        button("Text size / Standard", in: app).tap()
        _ = button("Text size / Large", in: app)
        if UIDevice.current.userInterfaceIdiom == .pad {
            XCUIDevice.shared.orientation = .portrait
            _ = button("Back", in: app)
            capture("Portrait tablet settings")
        }
        button("Move with left hand", in: app).tap()
        button("Back", in: app).tap()
        app.terminate()
        app.launch()
        button("Settings", in: app).tap()
        _ = button("Text size / Large", in: app)
        _ = button("Move with right hand", in: app)
    }

    @MainActor
    func testEnglishTrialAndTraining() throws { try inspectTrial(japanese: false) }

    @MainActor
    func testJapaneseTrialAndTraining() throws { try inspectTrial(japanese: true) }

    @MainActor
    private func inspectTrial(japanese: Bool) throws {
        let app = try launch(japanese: japanese)
        let language = japanese ? "ja" : "en"
        let entry = button(japanese ? "契約試練" : "Pact trials", in: app)
        capture("\(language)-01-title")
        entry.tap()
        let boss = button(japanese ? "02 / 聖歌隊" : "02 / The Choir", in: app, prefix: true)
        boss.tap()
        let selected = NSPredicate(format: "selected == YES")
        let pickedBoss = expectation(for: selected, evaluatedWith: boss)
        wait(for: [pickedBoss], timeout: 4)
        capture("\(language)-02-trials")
        let choose = japanese ? "契約を選ぶ" : "Choose a pact"
        button(choose, in: app).tap()
        let pact = button(japanese ? "聖域 /" : "Sacred Ground /", in: app, prefix: true)
        pact.tap()
        let pickedPact = expectation(for: selected, evaluatedWith: pact)
        wait(for: [pickedPact], timeout: 4)
        capture("\(language)-03-pact")
        button(japanese ? "署名して戦闘へ" : "Sign & enter combat", in: app).tap()
        _ = button(japanese ? "パリィ" : "Parry", in: app, prefix: true)
        capture("\(language)-04-boss")
        button(japanese ? "一時停止" : "Pause", in: app).tap()
        let end = japanese ? "出撃を終了" : "End run"
        let back = japanese ? "戻る" : "Back"
        let leave = button(end, in: app)
        let save = NSPredicate(format: "label == %@", japanese ? "保存してタイトルへ" : "Return to title with save")
        XCTAssertFalse(app.buttons.matching(save).firstMatch.exists)
        leave.tap()
        _ = button(back, in: app)
        button(end, in: app).tap()
        _ = button(choose, in: app)
        button(back, in: app).tap()
        button(japanese ? "遠征と訓練" : "Campaign & training", in: app).tap()
        button(japanese ? "訓練" : "Training", in: app).tap()
        _ = button(japanese ? "ダッシュ" : "Dash", in: app, prefix: true)
        let breach = NSPredicate(format: "label == %@", japanese ? "契約を破棄" : "Break pact")
        XCTAssertFalse(app.buttons.matching(breach).firstMatch.exists)
        capture("\(language)-05-training")
    }

    @MainActor
    func testInterruptionAndCheckpoint() throws {
        let app = try launch()
        button("Campaign & training", in: app).tap()
        button("Launch", in: app).tap()
        button("Enter this route", in: app).tap()
        button("Sign & enter combat", in: app).tap()
        _ = button("Parry", in: app, prefix: true)
        capture("Combat")
        XCUIDevice.shared.press(.home)
        app.activate()
        _ = button("Resume", in: app)
        button("Settings", in: app).tap()
        button("Sound room", in: app).tap()
        button("Next track", in: app, prefix: true).tap()
        button("BGM / On", in: app).tap()
        _ = button("BGM / Off", in: app)
        button("Next effect", in: app).tap()
        button("Play sound", in: app, prefix: true).tap()
        capture("Sound room during a paused expedition")
        button("Back", in: app).tap()
        _ = button("Sound room", in: app)
        button("Back", in: app).tap()
        button("Resume", in: app).tap()
        button("Pause", in: app).tap()
        button("Return to title with save", in: app).tap()
        _ = button("Continue expedition", in: app, prefix: true)
        app.terminate()
        app.launch()
        button("Continue expedition", in: app, prefix: true).tap()
        _ = button("Parry", in: app, prefix: true)
        capture("Recovered expedition")
    }
}
