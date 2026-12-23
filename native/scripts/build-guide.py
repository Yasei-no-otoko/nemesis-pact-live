#!/usr/bin/env python3
"""Print the JA and EN player guides with offline Edge and the game's original images."""
import argparse
import html
from pathlib import Path
from tempfile import TemporaryDirectory
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / ".artifacts/premium"
CSS = """
@page {size:1200px 750px;margin:0}
*{box-sizing:border-box}
html,body,h1,h2,p,ol,figure{margin:0;padding:0}
html{background:#06131c;color:#edf1e7;font-family:Barlow,JP,sans-serif;
    -webkit-print-color-adjust:exact;print-color-adjust:exact}
.page{width:1200px;height:750px;padding:0 56px;position:relative;
    background:radial-gradient(ellipse at 90% 0,#123735 0,transparent 51%),#07161f}
.page+.page{break-before:page}
.page:before{content:"";position:absolute;top:0;bottom:0;left:20px;border-left:1px solid #826646}
header,footer,.eyebrow{display:flex;align-items:center;gap:17px}
header{height:81px;font-size:17px;color:#d7b77f;letter-spacing:.12em}
header b{font:30px Face,serif;color:#ffe8bc;letter-spacing:.06em}
hr{flex:1;margin:0;border:none;border-top:1px solid #52645c}
footer{position:absolute;bottom:0;left:56px;right:56px;height:63px;
    font-size:16px;color:#a2baba;letter-spacing:.08em}
footer strong{color:#ffe8bc;font-weight:500;font-size:18px}
h1{font:52px/1.1 Face,JP;letter-spacing:.01em}
:lang(ja) h1{font:600 39px/1.3 JP}
h2{font-size:25px;font-weight:600;line-height:1.22;color:#aaf2d8;margin-bottom:10px}
:lang(ja) h2{font-size:22px}
p,td{font-size:20px;line-height:1.36;color:#dde7e5}
:lang(ja) p,:lang(ja) td{font-size:18px;line-height:1.55}
em{font-style:normal;color:#f5ce8d}
.intro{color:#c0d2d3;margin:14px 0 25px}
img{width:100%;height:auto;display:block;outline:1px solid #58685c;outline-offset:-1px}
.two,.three,.hero,.controls{display:grid;gap:28px}
.two{grid-template-columns:1fr 1fr}
.three{grid-template-columns:repeat(3,1fr)}
.three>div{border-top:1px solid #47605b;padding-top:22px}
.hero{grid-template-columns:595px 1fr;gap:38px;align-items:center;height:576px}
.hero h1{margin-bottom:24px}
.hero h2{margin-top:24px}
.hero figure p{margin:21px 0;color:#ebd0a1;font-size:21px;line-height:1.52}
.hero img{box-shadow:0 14px 20px #00101988}
.eyebrow{font-size:16px;color:#a3ebce;letter-spacing:.08em;margin-bottom:24px}
.num{color:#d0a56b;font-size:.8em;margin-right:12px;letter-spacing:.04em}
.shots{margin-bottom:26px}
.shift .shots{margin-bottom:21px}
.three img{margin-bottom:18px}
.path{margin-top:24px}
.note{border-left:3px solid #dbb572;margin-top:24px;padding:9px 20px;background:#0e2831}
table{width:100%;border-collapse:collapse;text-align:left;table-layout:fixed}
th{font-weight:500;color:#dfbe85;padding:10px 12px;font-size:18px;background:#133037}
td{padding:10px 12px;border-bottom:1px solid #28444d;vertical-align:middle}
td:first-child{color:#a4ebce}
.deals td{height:58px;line-height:1.23;font-size:18px}
:lang(ja) .deals td{font-size:17px}
.deals th:first-child{width:20%}
.deals th:nth-child(2){width:38%}
.controls{grid-template-columns:680px 1fr;gap:34px}
.controls h2{margin-top:20px}
.controls td,.controls th{font-size:18px;line-height:1.28;padding:7px 9px}
:lang(ja) .controls td,:lang(ja) .controls th{font-size:16px}
.controls tr{height:36px}
.controls .note{margin-top:17px}
.controls th:first-child{width:23%}
.controls th:nth-child(2){width:31%}
.controls th:last-child{width:24%}
.controls p{font-size:19px}
:lang(ja) .controls p{font-size:17px}
"""


def guide(lang, fonts):
    def t(ja, en):
        return html.escape(ja if lang == "ja" else en)

    captions = {
        "cover": t("緑青の砦と公証人に挑む自機", "A ship approaches the Notary at the citadel."),
        "first-warning": t("公証人から自機のいた場所へ伸びる破線", "A dashed line marks where your ship was."),
        "boss-2-laser": t("聖歌隊の2本のレーザーが聖域を通過する", "Two beams from the Choir cross the sanctuary."),
        "first-choices": t("左の聖域の契約を選んだ初回の署名画面", "Left-side Covenant selected before the duel."),
        "first-renegotiation": t("右の聖域を選び直した再交渉の画面", "Right-side Covenant selected in Parley."),
        "hangar": t("格納庫の機体と難易度の選択", "Ship and difficulty selectors in the hangar."),
        "workshop": t("遺物の購入と耐久力の回復", "Relics and hull repair options."),
        "trials-next": t("試練で集めた契約の印", "The trial list with an earned seal."),
        "sound-room": t("効果音01のレーザー予告を選択", "Effect 01, the laser warning, selected.")
    }

    def image(name):
        file = ART / (f"Gallery/{lang}/{name}.png" if name != "cover" else "StoreArt/steam-main.png")
        if not file.is_file():
            raise ValueError(f"Missing image {name}")
        return f'<img src="{file.as_uri()}" alt="{captions[name]}">'

    def section(heading, intro):
        return f'<h1>{heading}</h1><p class="intro">{intro}</p>'

    def block(title, text, number="", img=""):
        prefix = f'<span class="num">{number}</span>' if number else ""
        return f'<div>{image(img) if img else ""}<h2>{prefix}{title}</h2><p>{text}</p></div>'

    def columns(*blocks):
        return f'<div class="{"two" if len(blocks)==2 else "three"}">{"".join(blocks)}</div>'

    def shots(a, b):
        return f'<div class="two shots">{image(a)}{image(b)}</div>'

    def table(headers, rows, style=""):
        head = "".join(f"<th>{s}</th>" for s in headers)
        data = "".join("<tr>" + "".join(f"<td>{s}</td>" for s in row) + "</tr>" for row in rows)
        return f'<table class="{style}"><thead><tr>{head}</tr></thead><tbody>{data}</tbody></table>'

    pages = []
    def add(label, body):
        number = len(pages) + 1
        pages.append(f"""<section class="page">
        <header><b>NEMESIS PACT</b><hr><span>{label}</span></header>
        <main>{body}</main>
        <footer><span>FLIGHT MANUAL　/　1.4.0</span><hr><strong>{number:02d}　/　06</strong></footer>
        </section>""")

    add(t("初めての交渉", "FIRST CONTACT"), f"""
    <div class="hero">
    <figure>{image("cover")}
    <p>{t("弾を遅くすれば、砲台が増える。公証人の提案を一度だけ書き換え、反撃の道を作ろう。",
          "Slow the bullets and face extra turrets. Renegotiate once with the Notary to turn the fight around.")}</p>
    </figure>
    <div><div class="eyebrow">01　/　THE NOTARY<hr></div>
    <h1>{t("左の円を盾にする", "Take cover on the left")}</h1>
    {block(t("まずは一騎打ち", "Start a duel"), t(
        "タイトルで「初めての交渉」を開き、「左の聖域の契約」を選んで署名します。",
        "Choose First contact on the title screen. Pick Left-side Covenant and select Sign & enter combat."), "01")}
    {block(t("円の後ろへ移動", "Move behind the circle"), t(
        "自動で照準を合わせて射撃します。自機と公証人の間に緑の円が来るように動くと、通り抜ける敵弾が消えます。",
        "Your ship aims and fires automatically. Keep the green circle between you and the Notary. Enemy rounds disappear as they cross it."), "02")}
    {block(t("音を頼りに回避", "Listen for the warning"), t(
        "音が高くなり、破線が見えたら射線を外れましょう。レーザーは聖域を貫きます。",
        "A rising tone and a dashed line warn of a laser. Leave its path. The beam cuts straight through the circle."), "03")}
    </div></div>""")

    add(t("防御と反撃", "DEFENCE"), section(t("弾はパリィ、光線はダッシュ", "Parry rounds and dash through lasers"),
        t("左は公証人の予告線。右は聖歌隊が放った光線です。太い光線の上にとどまらないようにしましょう。",
          "The Notary takes aim on the left. On the right, the Choir fires. Keep moving until you clear the beam.")) +
        shots("first-warning", "boss-2-laser") +
        columns(
        block(t("パリィ", "Parry"), t("赤や金の弾が機体に届く直前に発動します。ジャスト反射は二重の輪と高い金属音が目印です。",
              "Parry red or gold rounds just before impact. A double ring and a high chime signal a perfect return."), "01"),
        block(t("ダッシュ", "Dash"), t("破線の外に出られないときは、発射の瞬間に線を横切る向きへダッシュします。",
              "If there is no time to leave the warning line, dash across it as the beam fires."), "02"),
        block(t("ノヴァ", "Nova"), t("反射やかすめでエネルギーをためます。逃げ道が塞がれたらノヴァで敵弾と光線を消します。",
              "Charge Nova by parrying and grazing shots. When you are trapped, use it to clear rounds and lasers."), "03")))

    add(t("初戦の再交渉", "PARLEY"), section(t("契約を動かす", "Shift the sanctuary"),
        t("初戦では開始8秒後から再交渉できます。一度も開かずに契約を保つと、約18秒で交渉画面が開きます。",
          "Parley unlocks eight seconds into the duel. Keep the pact and wait to see Parley open at 18 seconds.")) +
        shots("first-choices", "first-renegotiation") +
        columns(
        block(t("最初の署名", "Your first signature"), t("左の円に加え、敵弾が28%遅くなります。その代わりに砲台が増えます。戦ってから「再交渉」を開きましょう。",
              "The left pact slows enemy shots by 28%. Extra turrets arrive in return. Fight for a while, then open Parley."), "01"),
        block(t("変更は1回", "One change"), t("右の聖域への変更に署名すると円が移動し、弾速は元に戻り、自機の通常弾は35%弱まります。署名せずに戻れば選び直せます。",
              "Sign the right-side offer to move the circle, restore enemy shot speed and cut your gun damage by 35%. Cancel to keep the option open."), "02")))

    deals = [
        (t("緩慢な暴力", "Slow Violence"),
         t("敵弾が30%減速。弾数は約40%増加。", "Rounds slow by 30%. About 40% more rounds."),
         t("敵弾が15%減速。弾数は約15%増加。", "Rounds slow by 15%. About 15% more rounds.")),
        (t("送り返し", "Return to Sender"),
         t("反射威力2.2倍。通常弾の威力は25%減少。", "Reflections ×2.2. Gun damage falls 25%."),
         t("反射威力1.5倍。通常弾の威力は10%減少。", "Reflections ×1.5. Gun damage falls 10%.")),
        (t("硝子の契約", "Glass Covenant"),
         t("敵の耐久が30%減少。受けるダメージは2倍。", "30% less enemy hull. You take double damage."),
         t("ノヴァのエネルギー50で、次の被弾だけ等倍。", "Pay 50 Nova energy. The next hit deals normal damage.")),
        (t("停戦", "Ceasefire"),
         t("5秒ごとに1.3秒、敵弾と自機の射撃が停止。", "Bullets and guns stop for 1.3 s every 5 s."),
         t("3秒ごとに0.8秒、敵弾と自機の射撃が停止。", "Bullets and guns stop for 0.8 s every 3 s.")),
        (t("目撃者なし", "No Witnesses"),
         t("ボスの増援なし。ボスの攻撃が25%加速。", "No reinforcements. Boss attacks 25% faster."),
         t("増援を1体許し、ボスの攻撃加速を10%に抑える。", "One reinforcement. Boss attacks 10% faster.")),
        (t("聖域", "Sacred Ground"),
         t("中央の円で敵弾が消滅。通常弾の威力は22%減少。", "The circle clears shots. Guns lose 22% damage."),
         t("円を左右へ移動。通常弾の威力は22%減少のまま。", "Move the circle left or right. The 22% cost stays.")),
        (t("速く、恐れず", "Fast & Fearless"),
         t("ダッシュの待ち時間45%短縮。敵弾は30%加速。", "Dash wait −45%. Bullet speed +30%."),
         t("ダッシュの待ち時間25%短縮。敵弾は10%加速。", "Dash wait −25%. Bullet speed +10%."))]
    add(t("遠征の再交渉", "EXPEDITION"), section(t("7つの契約と修正案", "Seven pacts, seven trade-offs"),
        t("ボスの耐久が66%を下回り攻撃が変わると再交渉を開けます。ボスごとに変更は1回。比較や取り消しは何度でも。",
          "Open Parley after the boss changes attacks below 66% hull. Compare freely. You can sign one amendment per boss.")) +
        table((t("契約", "Pact"), t("最初の条件", "Original terms"), t("再交渉後の条件", "Amended terms")), deals, "deals"))

    add(t("出撃と記録", "PROGRESSION"), section(t("6区画を飛び抜ける", "Survive six sectors"),
        t("遠征は各区画で通常戦2回とボス戦1回、合計18戦です。進路を選び、契約を結んで出撃します。",
          "Pick a route and sign a pact in each sector. Two waves and one boss per sector make 18 encounters.")) +
        columns(
        block(t("機体を選ぶ", "Pick a ship"), t("「遠征と訓練」で3機体を比較します。最初は耐久の高いバスティオンと難易度アシストがおすすめです。",
              "Compare three ships under Campaign & training. Try Bastion and Assist for a more forgiving start."), "01", "hangar"),
        block(t("強化と修理", "Refit and repair"), t("通常戦の勝利ごとに強化を1つ選びます。貯めたクレジットで遺物を買うか、耐久を回復します。",
              "Choose an upgrade after each wave. Spend credits on relics or repair damage before the next fight."), "02", "workshop"),
        block(t("試練の印を集める", "Earn seals"), t("契約試練で契約を破棄せずに勝つと印を獲得。6体×3契約の全18個に、クリアした最高難易度が記録されます。",
              "Win a Pact trial without breaking the pact. Each of the 18 seals records your highest cleared difficulty."), "03", "trials-next")) +
        f"""<p class="note">{t("中断は「一時停止」→「保存してタイトルへ」。手動の遠征は1件保存され、戦闘中ならその戦いの最初から再開します。訓練や試練、デモで遠征は上書きされません。",
        "Pause and choose Return to title with save. One manual Expedition is saved. Resume at the start of the interrupted fight. Training, trials and demos leave your Expedition intact.")}</p>""")

    controls = [
        (t("決定", "Confirm"), t("方向キー ＋ Enter", "Arrows + Enter"), t("方向パッド ＋ A", "D-pad + A"), t("タップ", "Tap")),
        (t("移動", "Move"), t("WASD・方向キー", "WASD / arrows"), t("左スティック", "Left stick"), t("ドラッグ", "Drag")),
        (t("パリィ", "Parry"), t("E・右クリック", "E / right click"), "A", t("パリィ", "Parry")),
        (t("ダッシュ", "Dash"), "Space", "B", t("ダッシュ", "Dash")),
        (t("ノヴァ", "Nova"), "F", "Y", t("ノヴァ", "Nova")),
        (t("再交渉", "Parley"), "R", "X", t("再交渉", "Parley")),
        (t("契約破棄", "Break pact"), "Q", "LB", t("破棄", "Break pact")),
        (t("一時停止", "Pause"), "Esc / P", "Start", t("一時停止", "Pause")),
        (t("手動射撃", "Manual fire"), t("左ボタン長押し", "Hold left click"), t("右スティック", "Right stick"), t("逆側でドラッグ", "Drag opposite"))]
    add(t("操作とサウンド", "CONTROLS"), section(t("操作早見表", "Flight controls"),
        t("PCの全画面切り替えはF11。スマートフォンでは標準で左手が移動用です。設定で左右を入れ替えられます。",
          "Use F11 for full screen on Windows. On mobile, drag on the left to move. Swap hands in Settings.")) +
        f"""<div class="controls"><div>{table((t("操作", "Action"), "Windows", "XInput", t("タッチ", "Touch")), controls)}
        <p class="note">{t("初戦以外で手動射撃を使うには、照準・射撃アシストをオフにします。訓練では被弾しても耐久力が減りません。",
        "For manual fire outside First contact, turn off Aim & fire assist. Training lets you practice without losing hull.")}</p></div>
        <div>{image("sound-room")}<h2>{t("予告音を覚える", "Learn the warning tone")}</h2>
        <p>{t("設定のサウンドルームでBGMをオフにして、効果音01と02を順に試聴します。上昇音が予告、低い衝撃音が発射の合図です。",
        "Open the Sound room in Settings. Switch off the music and play effects 01 and 02. The rising tone warns you. The low impact marks the shot.")}</p>
        </div></div>""")

    faces = ""
    for family, file in (("Face", "InstrumentSerif-Regular"), ("Barlow", "Barlow-Medium"),
                         ("JP", "BIZUDPGothic-Regular")):
        font = (fonts / (file + ".ttf")).resolve(strict=True)
        faces += f'@font-face{{font-family:{family};src:url("{font.as_uri()}")}}'
    title = t("NEMESIS PACT　操縦ガイド", "NEMESIS PACT Flight Manual")
    return (f'<!doctype html><html lang="{lang}"><meta charset="utf-8"><title>{title}</title>'
            f'<style>{faces}{CSS}</style><body>{"".join(pages)}</body></html>')


def print_manual(args):
    args.out.mkdir(parents=True, exist_ok=True)
    with sync_playwright() as api, TemporaryDirectory() as directory:
        browser = api.chromium.launch(channel=args.channel, headless=True, args=[
            "--disable-gpu", "--disable-background-networking", "--mute-audio"])
        try:
            page = browser.new_page(offline=True, viewport={"width": 1200, "height": 750})
            page.emulate_media(media="print")
            for lang in ("ja", "en"):
                source = Path(directory) / f"guide-{lang}.html"
                source.write_text(guide(lang, args.fonts), encoding="utf-8")
                page.goto(source.as_uri())
                page.evaluate("async () => { await Promise.all(Array.from(document.fonts, f=>f.load())); await document.fonts.ready; await Promise.all(Array.from(document.images, i => i.decode())) }")
                pages = page.locator("section.page")
                if pages.count() != 6:
                    raise RuntimeError("Six pages required")
                if args.proofs:
                    args.proofs.mkdir(exist_ok=True, parents=True)
                room = []
                for i in range(6):
                    sheet = pages.nth(i)
                    room.append(sheet.evaluate("""p => {
                        const q=e=>p.querySelector(e).getBoundingClientRect();
                        if (p.scrollWidth > p.clientWidth || p.scrollHeight > p.clientHeight) return -999;
                        return Math.floor(q('footer').top-q('main').bottom)
                    }"""))
                    if args.proofs:
                        sheet.screenshot(path=args.proofs / f"{lang}-{i + 1}.png")
                print(lang, "free px above footer", room)
                if min(room) < 3:
                    raise RuntimeError(f"Review the {lang} page heights")
                target = args.out / f"NEMESIS-PACT-Manual-{lang}.pdf"
                pdf = page.pdf(prefer_css_page_size=True, print_background=True, tagged=True)
                if not pdf.startswith(b"%PDF") or b"%%EOF" not in pdf[-256:]:
                    raise RuntimeError("Incomplete manual")
                target.write_bytes(pdf)
                print(target.name, len(pdf))
        finally:
            browser.close()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, default=ART / "Manual")
    p.add_argument("--fonts", type=Path, default=ROOT / ".work/native-fonts")
    p.add_argument("--proofs", type=Path)
    p.add_argument("--channel", default="msedge")
    print_manual(p.parse_args())
