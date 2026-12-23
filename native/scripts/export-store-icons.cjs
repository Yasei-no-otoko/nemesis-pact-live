// Render the game emblem directly from its vector layers. No network or store access.
// Run with Node.js 22.2+ and Playwright. PACT_CHROMIUM can point to Edge.
const fs = require("node:fs");
const path = require("node:path");
const { crc32 } = require("node:zlib");
const { chromium } = require("playwright");
const root = path.resolve(__dirname, "../..");
const output = path.resolve(process.argv[2] || path.join(root, ".artifacts/premium/StoreArt"));

// The canvas uses sRGB. Explicitly tag encoders that omit the profile.
function taggedPng(png) {
  if (!png.subarray(0, 8).equals(Buffer.from("89504e470d0a1a0a", "hex")) ||
      png.readUInt32BE(16) !== 512 || png.readUInt32BE(20) !== 512 ||
      png[24] !== 8 || png[25] !== 6 || png.length + 13 > 1024 * 1024)
    throw Error("Expected 512 x 512 RGBA8 PNG at most 1 MiB");
  for (let at = 8; at < png.length; at += 12 + png.readUInt32BE(at)) {
    const chunk = png.toString("ascii", at + 4, at + 8);
    if (chunk === "sRGB") return png;
    if (chunk === "iCCP") throw Error("Unexpected color profile");
  }
  const chunk = Buffer.from("00000001735247420000000000", "hex");
  chunk.writeUInt32BE(crc32(chunk.subarray(4, 9)), 9);
  return Buffer.concat([png.subarray(0, 33), chunk, png.subarray(33)]);
}

async function render() {
  const layers = ["Background", "Foreground"].map(name => {
    const p = path.join(root, "native/ios/Artwork", "Notary" + name + ".svg");
    return "data:image/svg+xml;base64," + fs.readFileSync(p).toString("base64");
  });
  const browser = await chromium.launch({executablePath: process.env.PACT_CHROMIUM || undefined});
  try {
    const page = await browser.newPage({offline: true, serviceWorkers: "block"});
    const assets = await page.evaluate(async layers => {
      const decode = async src => {
        const img = new Image();
        img.src = src;
        await img.decode();
        return img;
      };
      const images = await Promise.all(layers.map(decode));
      async function draw(size, foregroundScale, type) {
        const canvas = document.createElement("canvas");
        canvas.width = canvas.height = size;
        const ctx = canvas.getContext("2d", {colorSpace: "srgb", alpha: true});
        const side = size * foregroundScale;
        const offset = (size - side) / 2;
        ctx.drawImage(images[0], 0, 0, size, size);
        ctx.drawImage(images[1], offset, offset, side, side);
        const pixels = ctx.getImageData(0, 0, size, size).data;
        for (let p = 3; p < pixels.length; p += 4) {
          if (pixels[p] !== 255) throw Error("The store background must fill the square");
        }
        const url = canvas.toDataURL(type, 0.99);
        const decoded = await decode(url);
        if (!url.startsWith("data:" + type + ";base64,") ||
            decoded.naturalWidth !== size || decoded.naturalHeight !== size)
          throw Error("Unexpected icon encoder output");
        return url.split(",")[1];
      }
      // Keep the six nibs clear of the edges. Enlarge the seal for compact lists.
      return [await draw(512, 1, "image/png"), await draw(184, 1.11, "image/jpeg")];
    }, layers);
    const png = taggedPng(Buffer.from(assets[0], "base64"));
    const jpg = Buffer.from(assets[1], "base64");
    fs.mkdirSync(output, {recursive: true});
    for (const [file, data] of [["google-play-icon.png", png], ["steam-shortcut.png", png],
                                ["steam-app.jpg", jpg]]) {
      fs.writeFileSync(path.join(output, file), data);
      console.log(file, data.length);
    }
  } finally {
    await browser.close();
  }
}

render().catch(err => { console.error(err); process.exitCode = 1; });
