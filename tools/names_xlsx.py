#!/usr/bin/env python3
"""Spreadsheet of the pack's creature names, with no library to install (an .xlsx is just a zip of XML).

  python3 tools/names_xlsx.py create [pack folder]   creates/updates pack/names.xlsx (keeps names already typed)
  python3 tools/names_xlsx.py read   <names.xlsx>    prints "file;name" lines (read by tools/pack.mjs)
"""
import json
import re
import sys
import zipfile
from pathlib import Path
from xml.sax.saxutils import escape
import xml.etree.ElementTree as ET

NS = {"m": "http://schemas.openxmlformats.org/spreadsheetml/2006/main"}


def read(path):
    """Returns the [A, B, C] rows of the first sheet (shared or inline strings)."""
    with zipfile.ZipFile(path) as z:
        shared = []
        if "xl/sharedStrings.xml" in z.namelist():
            for si in ET.fromstring(z.read("xl/sharedStrings.xml")).findall("m:si", NS):
                shared.append("".join(t.text or "" for t in si.iter("{%s}t" % NS["m"])))
        sheet = "xl/worksheets/sheet1.xml"
        rows = []
        for r in ET.fromstring(z.read(sheet)).iter("{%s}row" % NS["m"]):
            vals = {}
            for c in r.findall("m:c", NS):
                col = re.match(r"[A-Z]+", c.get("r", "A")).group(0)
                t = c.get("t")
                if t == "s":
                    v = shared[int(c.find("m:v", NS).text)]
                elif t == "inlineStr":
                    v = "".join(x.text or "" for x in c.iter("{%s}t" % NS["m"]))
                else:
                    e = c.find("m:v", NS)
                    v = e.text if e is not None else ""
                vals[col] = (v or "").strip()
            rows.append([vals.get("A", ""), vals.get("B", ""), vals.get("C", "")])
        return rows


def cell(ref, v, style=0):
    if isinstance(v, int):
        return f'<c r="{ref}" s="{style}"><v>{v}</v></c>'
    return f'<c r="{ref}" t="inlineStr" s="{style}"><is><t xml:space="preserve">{escape(str(v))}</t></is></c>'


def write(path, rows, help_lines):
    sheet_rows = []
    for i, r in enumerate(rows, 1):
        st = 1 if i == 1 else 0
        cells = [cell(f"A{i}", r[0], st), cell(f"B{i}", r[1], st if i == 1 else 2), cell(f"C{i}", r[2], st)]
        sheet_rows.append(f'<row r="{i}">{"".join(cells)}</row>')
    sheet1 = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
              '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">'
              '<sheetViews><sheetView workbookViewId="0"><pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews>'
              '<cols><col min="1" max="1" width="30" customWidth="1"/><col min="2" max="2" width="30" customWidth="1"/><col min="3" max="3" width="11" customWidth="1"/></cols>'
              f'<sheetData>{"".join(sheet_rows)}</sheetData></worksheet>')
    sheet2 = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
              '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">'
              '<cols><col min="1" max="1" width="110" customWidth="1"/></cols><sheetData>'
              + "".join(f'<row r="{i}">{cell(f"A{i}", l)}</row>' for i, l in enumerate(help_lines, 1))
              + "</sheetData></worksheet>")
    styles = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
              '<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">'
              '<fonts count="2"><font><sz val="12"/><name val="Calibri"/></font><font><b/><sz val="12"/><color rgb="FFFFFFFF"/><name val="Calibri"/></font></fonts>'
              '<fills count="4"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill>'
              '<fill><patternFill patternType="solid"><fgColor rgb="FF2B3040"/></patternFill></fill>'
              '<fill><patternFill patternType="solid"><fgColor rgb="FFFFF7D6"/></patternFill></fill></fills>'
              '<borders count="1"><border/></borders><cellStyleXfs count="1"><xf/></cellStyleXfs>'
              '<cellXfs count="3"><xf/><xf fontId="1" fillId="2" applyFont="1" applyFill="1"/><xf fillId="3" applyFill="1"/></cellXfs>'
              '</styleSheet>')
    files = {
        "[Content_Types].xml": '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
        '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>'
        '<Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/>'
        '<Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>'
        '<Override PartName="/xl/worksheets/sheet2.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>'
        '<Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/></Types>',
        "_rels/.rels": '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
        '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>',
        "xl/workbook.xml": '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" '
        'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets>'
        '<sheet name="names" sheetId="1" r:id="rId1"/><sheet name="how to" sheetId="2" r:id="rId2"/></sheets></workbook>',
        "xl/_rels/workbook.xml.rels": '<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
        '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/>'
        '<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet2.xml"/>'
        '<Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/></Relationships>',
        "xl/worksheets/sheet1.xml": sheet1,
        "xl/worksheets/sheet2.xml": sheet2,
        "xl/styles.xml": styles,
    }
    tmp = Path(str(path) + ".tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(name, data)
    tmp.replace(path)


def create(pack_dir):
    pack_dir = Path(pack_dir)
    pack = json.loads((pack_dir / "pack.json").read_text())
    stems = sorted({Path(c["file"]).stem for c in pack["creatures"]})
    known = set(stems)
    # base name = no shorter prefix is itself a file (bulu-night -> bulu)
    bases = [s for s in stems if not any("-".join(s.split("-")[:n]) in known for n in range(1, len(s.split("-"))))]
    count = {b: 0 for b in bases}
    for s in stems:
        parts = s.split("-")
        for n in range(1, len(parts) + 1):
            if "-".join(parts[:n]) in count:
                count["-".join(parts[:n])] += 1
                break
    out = pack_dir / "names.xlsx"
    old = {}
    if out.exists():
        old = {r[0]: r[1] for r in read(out)[1:] if r[0]}
    rows = [["file", "name", "files"]] + [[b, old.get(b, ""), count[b]] for b in bases]
    help_lines = [
        "Column A: base file name (do not edit).",
        "Column B: the name you want. Empty = keep the current name.",
        "Column C: number of files involved: variants (-night, -f, ...) get this name followed by their suffix.",
        "Then: node tools/pack.mjs (and restart the relay).",
    ]
    write(out, rows, help_lines)
    filled = sum(1 for r in rows[1:] if r[1])
    print(f"{out}: {len(bases)} base names for {len(stems)} files ({filled} already filled in)")


if __name__ == "__main__":
    if sys.argv[1] == "create":
        create(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).resolve().parent.parent / "pack")
    else:
        for a, b, _ in read(sys.argv[2])[1:]:
            if a and b:
                print(f"{a};{b}")
