// Optional export. The app target uses the checked-in PNG and needs no JS dependencies.
const {chromium} = require("playwright");
const fs = require("node:fs");
const path = require("node:path");
const output = path.join(__dirname, "../NemesisPact/Assets.xcassets/AppIcon.appiconset");

async function render() {
  const layers = ["NotaryBackground.svg", "NotaryForeground.svg"].map(file =>
    fs.readFileSync(path.join(__dirname, file), "utf8"));
  const browser = await chromium.launch({
    executablePath: process.env.PACT_CHROMIUM || undefined,
    headless: true
  });
  try {
    const page = await browser.newPage({viewport: {width: 1024, height: 1024}, deviceScaleFactor: 1});
    await page.setContent("<style>body{margin:0}svg{position:absolute;inset:0}</style>" + layers.join(""));
    const icon = await page.screenshot({type: "png"});
    if (icon[25] !== 2) throw Error("App Store icons must be RGB without an alpha channel");
    fs.mkdirSync(output, {recursive: true});
    fs.writeFileSync(path.join(output, "AppIcon.png"), icon);
  } finally {
    await browser.close();
  }
}
render().catch(e => {console.error(e); process.exitCode = 1;});
