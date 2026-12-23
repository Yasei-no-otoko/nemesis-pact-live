"""Exercise the unpacked review page offline with Python Playwright and Edge."""
import argparse
from pathlib import Path
from time import monotonic
from playwright.sync_api import sync_playwright


def check(page, root, output):
    errors = []

    def observe(predicate):
        # Poll outside the page so that the release CSP can prohibit eval.
        until = monotonic() + 20
        while not page.evaluate(f"Boolean({predicate})"):
            if monotonic() >= until:
                raise AssertionError((predicate, errors))
            page.wait_for_timeout(40)

    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda msg: errors.append(msg.text[:200]) if msg.type == "error" else None)
    page.on("request", lambda request: errors.append(request.url) if not request.url.startswith("file:") else None)
    page.goto((root / "index.html").as_uri())
    observe("Number.isFinite(film.duration) && Number.isFinite(score.duration)")
    assert abs(page.evaluate("film.duration") - 33.45) < .04
    assert 88 < page.evaluate("score.duration") < 90
    assert page.evaluate("scenes.length===42&&phoneScenes.length===8&&new Set(scenes.map(s=>s[0])).size===42")
    assert page.evaluate("track.length===18&&samples.length===17")
    page.click("#showArt")
    observe("document.querySelector('#storeproof').open")
    unique = page.evaluate("""async () => {
        let items=Array.from(document.querySelectorAll('.artgrid img'));
        await Promise.all(items.map(async img => {
            img.loading='eager';
            await img.decode();
            if (img.naturalWidth !== +img.getAttribute('width') ||
                img.naturalHeight !== +img.getAttribute('height') ||
                img.parentElement.href !== img.src) throw Error(img.src);
        }));
        return new Set(items.map(img=>img.src)).size;
    }""")
    assert unique == 12
    print("PASS all 12 store images, labels, original files and decoded dimensions")
    for width in (320, 375, 480, 650, 768, 801, 970, 1024, 1280, 1920):
        page.set_viewport_size({"width": width, "height": 850})
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth"), width
        assert page.evaluate("samples.every(x=>x.scrollWidth<=x.clientWidth&&x.clientHeight>=44)"), width
        if width in (375, 1280) and output:
            page.evaluate("scrollTo(0,0)")
            page.screenshot(path=output / f"page-{width}.png")
            page.locator("#music").screenshot(path=output / f"music-{width}.png")
            page.locator("#storeproof").screenshot(path=output / f"assets-{width}.png")
    page.click("#storeproof > summary")
    assert not page.locator("#storeproof").evaluate("d=>d.open")
    page.set_viewport_size({"width": 1320, "height": 850})
    for language in ("ja", "en"):
        page.click("#" + language)
        observe("film.readyState>=1")
        assert "Preview-" + language + ".mp4" in page.evaluate("film.currentSrc")
        assert "Gameplay-" + language + ".mp4" in page.locator("#fullFilm").get_attribute("href")
        assert "Preview-" + language + ".mp4" in page.locator("#openFilm").get_attribute("href")
        manual = f"Manual/NEMESIS-PACT-Manual-{language}.pdf"
        assert page.locator("#handbook").get_attribute("href") == manual
        assert (root / manual).read_bytes().startswith(b"%PDF-")
        page.evaluate("film.play()")
        observe("film.currentTime>.2")
        page.evaluate("score.play()")
        observe("film.paused&&score.currentTime>.1")
        page.evaluate("score.pause()")
        for control, folder, count in (("browse", "Gallery", 42), ("phone", "GooglePlay", 8)):
            page.click("#" + control)
            for i in range(count):
                observe("id('image').complete&&id('image').naturalWidth===1920")
                assert page.evaluate("position") == i
                assert f"{folder}/{language}/" in page.locator("#image").get_attribute("src")
                assert page.evaluate("id('image').src === id('original').href")
                page.keyboard.press("ArrowRight")
            assert page.evaluate("position") == 0
            page.keyboard.press("Escape")
            observe("!viewer.open")
        page.click('.shot[data-shot="sound-room"]')
        observe("viewer.open&&id('image').complete")
        assert page.locator("#image").get_attribute("src") == f"Gallery/{language}/sound-room.png"
        page.click("#dismiss")
        print("PASS", language, "video, 42 Windows scenes and 8 Android captures")
    page.click("#trackPrev")
    observe("track.selectedIndex===17 && score.currentTime>.01 && !score.paused")
    page.click("#trackNext")
    observe("track.selectedIndex===0 && score.currentTime>.01 && !score.paused")
    for i in range(1, 18):
        page.select_option("#track", index=i)
        observe("score.currentSrc.endsWith(track.value)&&score.duration>40&&score.currentTime>.02")
        assert not page.evaluate("score.paused")
    for i in range(1, 18):
        page.click(f'button[data-sample="Audio/Effects/SE-{i:02d}.wav"]')
        observe("sample.currentSrc.endsWith(currentSample.dataset.sample)&&"
                               "sample.duration>.1&&sample.currentTime>0&&sample.error===null")
        assert not page.evaluate("score.paused")
    page.click("#stopAudio")
    assert page.evaluate("sample.paused&&score.paused&&stopAudio.disabled")
    page.locator("#fxVolume").press("Home")
    assert page.evaluate("sample.volume===0")
    page.locator("#fxVolume").press("End")
    assert page.evaluate("sample.volume===1")
    page.click('[data-sample$="SE-01.wav"]')
    observe("!sample.paused&&sample.currentTime>0&&score.paused")
    page.evaluate("film.play()")
    observe("sample.paused&&score.paused&&!film.paused")
    for link in page.locator("a[href]").evaluate_all("(items)=>items.map(a=>a.getAttribute('href'))"):
        assert link.startswith("#") or (root / link).is_file(), link
    assert not errors, errors
    print("PASS offline navigation, 10 viewport sizes, 17 tracks, 17 effects, volume and playback controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, default=Path(".artifacts/premium"), nargs="?")
    parser.add_argument("--screens", type=Path)
    parser.add_argument("--channel", default="msedge")
    args = parser.parse_args()
    if args.screens:
        args.screens.mkdir(parents=True, exist_ok=True)
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(channel=args.channel, headless=True,
            args=["--disable-gpu", "--disable-background-networking", "--mute-audio"])
        try:
            view = browser.new_page(viewport={"width": 1440, "height": 980}, offline=True)
            check(view, args.folder.resolve(), args.screens)
        finally:
            browser.close()
