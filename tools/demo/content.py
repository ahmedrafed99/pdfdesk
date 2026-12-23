"""Makes the fictional documents and signature the demo shows. Printed to PDF by the installed Microsoft Edge."""
import shutil
import subprocess
from PIL import Image, ImageDraw, ImageFont
from common import CONTENT, DATA, PROPOSAL, EXTRAS

EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
STYLE = """<style>
@page { size: A4; margin: 22mm 20mm }
body { font: 12.5pt/1.65 Georgia, serif; color: #1c1b19; margin: 0 }
h1 { font-size: 30pt; line-height: 1.15; margin: 0 0 4pt } h2 { font-size: 17pt; margin: 22pt 0 6pt }
.kicker { font: 700 9pt 'Segoe UI', sans-serif; letter-spacing: .22em; color: #a4552f; text-transform: uppercase }
section { break-after: page } section:last-child { break-after: auto }
table { width: 100%; border-collapse: collapse; margin-top: 10pt } td { border-bottom: 1px solid #d8d2c6; padding: 7pt 0 }
td + td { text-align: right } svg { display: block; margin: 16pt 0; width: 100% }
.sign { margin-top: 70pt; border-top: 1px solid #444; width: 230pt; padding-top: 4pt; font-size: 10pt }
</style>"""

ELEVATION = """<svg viewBox="0 0 640 230"><rect width="640" height="230" fill="#efe9dd"/>
<rect x="60" y="80" width="520" height="130" fill="#c9785a"/><path d="M40 84 320 20 600 84Z" fill="#3d4f5c"/>
<g fill="#f6f2e8"><rect x="96" y="112" width="86" height="62"/><rect x="214" y="112" width="86" height="62"/>
<rect x="452" y="112" width="86" height="62"/></g><rect x="344" y="112" width="70" height="98" fill="#3d4f5c"/>
<rect y="210" width="640" height="20" fill="#8a9a6b"/></svg>"""

PLAN = """<svg viewBox="0 0 640 520" stroke="#333" fill="none" stroke-width="5"><rect x="20" y="20" width="600" height="480"/>
<path d="M250 20V300M20 300H620M430 300V500"/><g stroke="none" fill="#333" font="Georgia" font-size="24">
<text x="80" y="170">Studio</text><text x="380" y="170">Gallery</text><text x="170" y="410">Workshop</text>
<text x="490" y="410">Store</text></g></svg>"""


def page(title, body):
    return f"<section><div class='kicker'>Harbour Studio</div>{title}{body}</section>"


PROPOSAL_HTML = "".join([
    page("<h1>Renovating the<br>old boathouse</h1>", ELEVATION +
         "<h2>Summary</h2><p>The boathouse on Quay Lane has stood empty for six winters. We propose to reopen it as a "
         "working studio with a small public gallery, keeping the brick shell and the slate roof. The work can be "
         "finished before the summer season, and the gallery can open its doors in June.</p>"
         "<p>This proposal sets out the design, the order of the work and what it will cost.</p>"),
    page("<h2>The design</h2>", "<p>Daylight leads the plan. Tall north windows light the studio all day without glare, "
         "while the gallery faces the water. A wide sliding door joins the two, so a single room can hold an opening "
         "night for eighty people.</p><p>Materials are plain and local: lime plaster, reclaimed oak and blackened "
         "steel. Each can be repaired by hand.</p><h2>Warmth and power</h2><p>A heat pump under the floor and panels "
         "on the south roof cover most of the yearly demand. The thick walls are insulated from the inside, so the "
         "brick stays as it is.</p><h2>Access</h2><p>One level floor from the lane to the water, with a door wide "
         "enough for large canvases.</p>"),
    page("<h2>Schedule</h2>", "<table><tr><td>Survey and permits</td><td>January</td></tr><tr><td>Roof and masonry</td>"
         "<td>February to March</td></tr><tr><td>Windows, floor and heating</td><td>April</td></tr><tr><td>Plaster, "
         "joinery and fittings</td><td>May</td></tr><tr><td>Opening</td><td>June</td></tr></table><h2>Budget</h2>"
         "<table><tr><td>Structure and roof</td><td>48,000</td></tr><tr><td>Windows and doors</td><td>22,500</td></tr>"
         "<tr><td>Heating and power</td><td>19,000</td></tr><tr><td>Interior</td><td>27,500</td></tr>"
         "<tr><td><b>Total</b></td><td><b>117,000</b></td></tr></table>"),
    page("<h2>Agreement</h2>", "<p>If you are happy with this proposal, sign below and we will book the survey for the "
         "first week of January.</p><div class='sign'>Client signature</div>"),
])


def print_pdf(body, target):
    source = target.with_suffix(".html")
    source.write_text(f"<!doctype html><meta charset=utf-8><title>{target.stem}</title>{STYLE}{body}", encoding="utf-8")
    subprocess.run([EDGE, "--headless", "--disable-gpu", "--no-pdf-header-footer", "--generate-pdf-document-outline",
                    f"--user-data-dir={CONTENT / 'edge'}", f"--print-to-pdf={target}", source.as_uri()],
                   check=True, capture_output=True, timeout=90)


def signature(folder):
    """A made-up person's signature, saved the way the app keeps its own."""
    folder.mkdir(parents=True, exist_ok=True)
    font = ImageFont.truetype(r"C:\Windows\Fonts\segoesc.ttf", 110)
    img = Image.new("RGBA", (1000, 220), (0, 0, 0, 0))
    ImageDraw.Draw(img).text((24, 20), "Robin Vale", font=font, fill=(29, 63, 191, 255))
    img.crop(img.getbbox()).save(folder / "demo.png")
    (folder / "demo.txt").write_text("Robin Vale", encoding="utf-8")


def make():
    CONTENT.mkdir(parents=True, exist_ok=True)
    if DATA.exists():
        shutil.rmtree(DATA)     # only ever the demo's own folder under native/build
    print_pdf(PROPOSAL_HTML, PROPOSAL)
    print_pdf(page("<h1>Floor plan</h1>", PLAN), EXTRAS[0])
    print_pdf(page("<h1>Cost estimate</h1>", "<table><tr><td>Survey</td><td>2,400</td></tr><tr><td>Scaffolding</td>"
                   "<td>6,800</td></tr><tr><td>Slate repairs</td><td>11,200</td></tr><tr><td>Lime plaster</td>"
                   "<td>7,900</td></tr></table>"), EXTRAS[1])
    signature(DATA / "signatures")


if __name__ == "__main__":
    make()
