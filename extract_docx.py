import zipfile, xml.etree.ElementTree as ET, sys, os, re

NS = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"

def extract(path):
    with zipfile.ZipFile(path) as z:
        with z.open("word/document.xml") as f:
            tree = ET.parse(f)
    root = tree.getroot()
    paragraphs = []
    for p in root.iter(f"{{{NS}}}p"):
        runs = "".join(r.text or "" for r in p.iter(f"{{{NS}}}t"))
        if runs.strip():
            paragraphs.append(runs.strip())
    return "\n\n".join(paragraphs)

for src in sys.argv[1:]:
    out = os.path.splitext(src)[0] + ".txt"
    text = extract(src)
    with open(out, "w", encoding="utf-8") as f:
        f.write(text)
    print(f"extracted: {src} -> {out} ({len(text.splitlines())} lines)")
