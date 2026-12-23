// Optional artwork export. The Android build uses the checked-in resources.
const fs = require("node:fs");
const path = require("node:path");
const { chromium } = require("playwright");

async function exportIcons() {
  const source = path.join(__dirname, "../ios/Artwork");
  const [back, front] = ["Background", "Foreground"].map(name =>
    fs.readFileSync(path.join(source, "Notary" + name + ".svg"), "utf8"));
  const browser = await chromium.launch({ executablePath: process.env.PACT_CHROMIUM || undefined });
  try {
    const page = await browser.newPage({ deviceScaleFactor: 1 });
    async function render(file, layers, size, inset = 0) {
      await page.setViewportSize({ width: size, height: size });
      const span = size - 2 * inset;
      await page.setContent(`<style>body{margin:0}svg{position:absolute;inset:${inset}px;
        width:${span}px;height:${span}px}</style>${layers}`);
      const output = path.join(__dirname, "app/src/main/res", file + ".png");
      fs.mkdirSync(path.dirname(output), { recursive: true });
      await page.screenshot({ path: output, omitBackground: true });
    }
    // xxxhdpi raster layers are 108 dp. The outermost nib is just inside
    // the guaranteed 66 dp diameter when drawn in a 312 px square.
    await render("drawable-xxxhdpi/notary_background", back, 432);
    await render("drawable-xxxhdpi/notary_foreground", front, 432, 60);
  } finally {
    await browser.close();
  }
}

exportIcons().catch(error => { console.error(error); process.exitCode = 1; });
