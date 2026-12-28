# Puts the engine, the fonts and the logo into web/page.html: pack.py <engine.wasm> <output.html>
import base64, io, pathlib, re, sys
from fontTools import subset
from fontTools.ttLib import TTFont

root = pathlib.Path(__file__).resolve().parent.parent
page = (root / "web/page.html").read_text()
name = re.search(r'set\(UNI_PRODUCT_NAME "([^"]+)"', (root / "CMakeLists.txt").read_text()).group(1)


def font(file):
    options = subset.Options()
    options.flavor = "woff2"
    face = TTFont(root / "Resources/fonts" / file)
    s = subset.Subsetter(options)
    s.populate(unicodes=range(0x20, 0x17F))
    s.subset(face)
    out = io.BytesIO()
    face.flavor = "woff2"
    face.save(out)
    return base64.b64encode(out.getvalue()).decode()


parts = {
    "ENGINE": base64.b64encode(pathlib.Path(sys.argv[1]).read_bytes()).decode(),
    "MEDIUM": font("Geist-Medium.ttf"),
    "LIGHT": font("Geist-Light.ttf"),
    "MONO": font("GeistMono-Regular.ttf"),
    "WIDE": font("Michroma-Regular.ttf"),
    "LOGO": (root / "Resources/logo/fortyvolts-lockup.svg").read_text().replace("#000000", "currentColor").replace("<svg ", '<svg role="img" aria-label="FortyVolts" '),
    "NAME": name,
}
for key, value in parts.items():
    page = page.replace("{{" + key + "}}", value)
pathlib.Path(sys.argv[2]).write_text(page)
print(sys.argv[2], round(len(page) / 1024), "KB")
