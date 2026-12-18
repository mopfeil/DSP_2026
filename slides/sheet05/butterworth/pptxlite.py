"""Tiny PPTX writer (stdlib only): text boxes, shapes, arrows, pictures,
code blocks and speaker notes on blank 16:9 slides.

Written because the lecture machine has no Node.js / python-pptx; the
output is plain OOXML and opens in PowerPoint, LibreOffice and Keynote.
"""
import re
import struct
import zipfile
from xml.sax.saxutils import escape

EMU = 914400
W_IN, H_IN = 13.333, 7.5

NS = ('xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
      'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" '
      'xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main"')
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PKG_REL = "http://schemas.openxmlformats.org/package/2006/relationships"
CT = "application/vnd.openxmlformats-officedocument.presentationml"


def emu(inches):
    return int(round(inches * EMU))


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    w, h = struct.unpack(">II", head[16:24])
    return w, h


GRP = ('<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
       '<p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/>'
       '<a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>')


def run_xml(r, base):
    """r: str or dict(text, size, bold, italic, color, font, sub, sup, link_rid)."""
    if isinstance(r, str):
        r = {"text": r}
    o = dict(base)
    o.update(r)
    attrs = f'lang="en-US" sz="{int(o.get("size", 16) * 100)}"'
    if o.get("bold"):
        attrs += ' b="1"'
    if o.get("italic"):
        attrs += ' i="1"'
    if o.get("sub"):
        attrs += ' baseline="-25000"'
    if o.get("sup"):
        attrs += ' baseline="30000"'
    if o.get("link_rid"):
        attrs += ' u="sng"'
    attrs += ' dirty="0"'
    inner = f'<a:solidFill><a:srgbClr val="{o.get("color", "1B1F24")}"/></a:solidFill>'
    font = o.get("font")
    if font:
        inner += f'<a:latin typeface="{font}"/><a:cs typeface="{font}"/>'
    if o.get("link_rid"):
        inner += f'<a:hlinkClick r:id="{o["link_rid"]}"/>'
    return f'<a:r><a:rPr {attrs}>{inner}</a:rPr><a:t>{escape(o["text"])}</a:t></a:r>'


def para_xml(p, base):
    """p: str, list of runs, or dict(runs, align, bullet, space_after, level)."""
    if isinstance(p, str):
        p = {"runs": [p]}
    elif isinstance(p, list):
        p = {"runs": p}
    algn = {"l": "l", "c": "ctr", "r": "r"}[p.get("align", base.get("align", "l"))]
    ppr = f'algn="{algn}"'
    inner = ""
    sa = p.get("space_after", base.get("space_after", 0))
    if p.get("line"):
        inner += f'<a:lnSpc><a:spcPct val="{int(p["line"] * 100000)}"/></a:lnSpc>'
    if sa:
        inner += f'<a:spcAft><a:spcPts val="{int(sa * 100)}"/></a:spcAft>'
    if p.get("bullet"):
        ppr += ' marL="285750" indent="-285750"'
        bc = p.get("bullet_color", base.get("bullet_color", "D7263D"))
        inner += (f'<a:buClr><a:srgbClr val="{bc}"/></a:buClr>'
                  '<a:buFont typeface="Arial"/><a:buChar char="&#8226;"/>')
    else:
        inner += '<a:buNone/>'
    runs = "".join(run_xml(r, base) for r in p["runs"])
    end = f'<a:endParaRPr lang="en-US" sz="{int(base.get("size", 16) * 100)}" dirty="0"/>'
    return f'<a:p><a:pPr {ppr}>{inner}</a:pPr>{runs}{end}</a:p>'


class Slide:
    def __init__(self, deck, bg=None):
        self.deck = deck
        self.bg = bg
        self.shapes = []
        self.images = []          # (rId, media name)
        self.links = []           # (rId, url)
        self.notes = None
        self.next_id = 2

    def _id(self):
        i = self.next_id
        self.next_id += 1
        return i

    def _sp(self, name, x, y, w, h, geom="rect", fill=None, line=None, line_w=1.0,
            body="", radius=None, shadow=False, text_box=False, extra_geom=""):
        sid = self._id()
        av = ""
        if radius is not None:
            av = f'<a:avLst><a:gd name="adj" fmla="val {int(radius)}"/></a:avLst>'
        else:
            av = "<a:avLst/>"
        fill_xml = (f'<a:solidFill><a:srgbClr val="{fill}"/></a:solidFill>' if fill else "<a:noFill/>")
        line_xml = (f'<a:ln w="{int(line_w * 12700)}"><a:solidFill><a:srgbClr val="{line}"/></a:solidFill></a:ln>'
                    if line else "<a:ln><a:noFill/></a:ln>")
        eff = ""
        if shadow:
            eff = ('<a:effectLst><a:outerShdw blurRad="76200" dist="25400" dir="5400000" '
                   'algn="t" rotWithShape="0"><a:srgbClr val="000000"><a:alpha val="18000"/>'
                   '</a:srgbClr></a:outerShdw></a:effectLst>')
        tb = ' txBox="1"' if text_box else ""
        self.shapes.append(
            f'<p:sp><p:nvSpPr><p:cNvPr id="{sid}" name="{escape(name)}"/><p:cNvSpPr{tb}/><p:nvPr/></p:nvSpPr>'
            f'<p:spPr><a:xfrm><a:off x="{emu(x)}" y="{emu(y)}"/><a:ext cx="{emu(w)}" cy="{emu(h)}"/></a:xfrm>'
            f'<a:prstGeom prst="{geom}">{av}</a:prstGeom>{fill_xml}{line_xml}{eff}</p:spPr>'
            f'{body}</p:sp>')

    @staticmethod
    def _body(paras, base, anchor="t", inset=(0.1, 0.05, 0.1, 0.05), autofit=False):
        l, t, r, b = (emu(v) for v in inset)
        anc = {"t": "t", "m": "ctr", "b": "b"}[anchor]
        fit = "<a:normAutofit/>" if autofit else ""
        ps = "".join(para_xml(p, base) for p in paras)
        return (f'<p:txBody><a:bodyPr wrap="square" lIns="{l}" tIns="{t}" rIns="{r}" bIns="{b}" '
                f'anchor="{anc}" rtlCol="0">{fit}</a:bodyPr><a:lstStyle/>{ps}</p:txBody>')

    def text(self, x, y, w, h, paras, name="Text", anchor="t", inset=(0, 0, 0, 0), **base):
        if isinstance(paras, (str, dict)):
            paras = [paras]
        base.setdefault("font", self.deck.body_font)
        self._sp(name, x, y, w, h, body=self._body(paras, base, anchor, inset), text_box=True)

    def box(self, x, y, w, h, fill=None, line=None, line_w=1.0, paras=None, name="Box",
            geom="rect", radius=None, anchor="m", inset=(0.15, 0.08, 0.15, 0.08), shadow=False, **base):
        body = ""
        if paras is not None:
            if isinstance(paras, (str, dict)):
                paras = [paras]
            base.setdefault("font", self.deck.body_font)
            body = self._body(paras, base, anchor, inset)
        else:
            body = self._body([""], {"size": 10}, "m", (0, 0, 0, 0))
        self._sp(name, x, y, w, h, geom=geom, fill=fill, line=line, line_w=line_w,
                 body=body, radius=radius, shadow=shadow)

    def arrow(self, x1, y1, x2, y2, color="1B1F24", w=2.0, name="Arrow", head=True):
        sid = self._id()
        fx = x2 < x1
        fy = y2 < y1
        x, y = min(x1, x2), min(y1, y2)
        cx, cy = abs(x2 - x1), abs(y2 - y1)
        flip = (' flipH="1"' if fx else "") + (' flipV="1"' if fy else "")
        tail = '<a:tailEnd type="triangle" w="med" len="med"/>' if head else ""
        self.shapes.append(
            f'<p:cxnSp><p:nvCxnSpPr><p:cNvPr id="{sid}" name="{name}"/><p:cNvCxnSpPr/><p:nvPr/></p:nvCxnSpPr>'
            f'<p:spPr><a:xfrm{flip}><a:off x="{emu(x)}" y="{emu(y)}"/><a:ext cx="{emu(cx)}" cy="{emu(cy)}"/></a:xfrm>'
            f'<a:prstGeom prst="straightConnector1"><a:avLst/></a:prstGeom>'
            f'<a:ln w="{int(w * 12700)}"><a:solidFill><a:srgbClr val="{color}"/></a:solidFill>{tail}</a:ln>'
            f'</p:spPr></p:cxnSp>')

    def picture(self, path, x, y, w=None, h=None, name="Picture", descr=""):
        pw, ph = png_size(path)
        if w is None:
            w = h * pw / ph
        if h is None:
            h = w * ph / pw
        media = self.deck.add_media(path)
        rid = f"rId{len(self.images) + 2}"
        self.images.append((rid, media))
        sid = self._id()
        self.shapes.append(
            f'<p:pic><p:nvPicPr><p:cNvPr id="{sid}" name="{name}" descr="{escape(descr)}"/>'
            f'<p:cNvPicPr><a:picLocks noChangeAspect="1"/></p:cNvPicPr><p:nvPr/></p:nvPicPr>'
            f'<p:blipFill><a:blip r:embed="{rid}"/><a:stretch><a:fillRect/></a:stretch></p:blipFill>'
            f'<p:spPr><a:xfrm><a:off x="{emu(x)}" y="{emu(y)}"/><a:ext cx="{emu(w)}" cy="{emu(h)}"/></a:xfrm>'
            f'<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>')
        return w, h

    def code(self, x, y, w, h, source, size=12, name="Code", highlight=()):
        """Dark code panel with simple C syntax colours.
        highlight: 1-based line numbers drawn in the accent colour."""
        paras = []
        for i, line in enumerate(source.rstrip("\n").split("\n"), 1):
            runs = c_runs(line, size, self.deck.code_font, hot=(i in highlight))
            paras.append({"runs": runs or [{"text": " "}], "line": 1.0})
        base = {"size": size, "font": self.deck.code_font, "color": "D8DEE4"}
        self._sp(name, x, y, w, h, geom="roundRect", fill="161B22", radius=2500,
                 body=self._body(paras, base, "t", (0.2, 0.15, 0.2, 0.1)))

    def link(self, url):
        """rId of an external hyperlink; put it in a run as link_rid."""
        rid = f"rIdL{len(self.links) + 1}"
        self.links.append((rid, url))
        return rid

    def notes_text(self, text):
        self.notes = text

    def xml(self):
        bg = ""
        if self.bg:
            bg = (f'<p:bg><p:bgPr><a:solidFill><a:srgbClr val="{self.bg}"/></a:solidFill>'
                  '<a:effectLst/></p:bgPr></p:bg>')
        return (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:sld {NS}><p:cSld>{bg}'
                f'<p:spTree>{GRP}{"".join(self.shapes)}</p:spTree></p:cSld>'
                '<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sld>')


KEYWORDS = {"static", "void", "float", "double", "const", "int", "for", "return", "struct",
            "typedef", "long", "if", "else", "switch", "case", "default", "sizeof", "while"}


def c_runs(line, size, font, hot=False):
    runs = []
    m = re.search(r"/\*.*?(\*/|$)|//.*$", line)
    code_part, comment = (line[:m.start()], line[m.start():]) if m else (line, "")
    for tok in re.findall(r"[A-Za-z_]\w*|\d+\.?\d*(?:e-?\d+)?f?|\s+|.", code_part):
        if hot:
            col = "FFB000"
        elif tok in KEYWORDS:
            col = "7AB8F5"
        elif re.fullmatch(r"\d+\.?\d*(?:e-?\d+)?f?", tok):
            col = "E8B86D"
        else:
            col = "D8DEE4"
        if runs and runs[-1]["color"] == col:
            runs[-1]["text"] += tok
        else:
            runs.append({"text": tok, "color": col, "size": size, "font": font})
    if comment:
        runs.append({"text": comment, "color": "8FB573", "size": size, "font": font, "italic": True})
    return runs


THEME = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<a:theme xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" name="DSP Butterworth">
<a:themeElements>
<a:clrScheme name="DSP Butterworth">
<a:dk1><a:srgbClr val="1B1F24"/></a:dk1><a:lt1><a:srgbClr val="FFFFFF"/></a:lt1>
<a:dk2><a:srgbClr val="2B3540"/></a:dk2><a:lt2><a:srgbClr val="EEF1F3"/></a:lt2>
<a:accent1><a:srgbClr val="D7263D"/></a:accent1><a:accent2><a:srgbClr val="4A6274"/></a:accent2>
<a:accent3><a:srgbClr val="FFB000"/></a:accent3><a:accent4><a:srgbClr val="9AA5AE"/></a:accent4>
<a:accent5><a:srgbClr val="2E7D6B"/></a:accent5><a:accent6><a:srgbClr val="6B4E9B"/></a:accent6>
<a:hlink><a:srgbClr val="D7263D"/></a:hlink><a:folHlink><a:srgbClr val="6B4E9B"/></a:folHlink>
</a:clrScheme>
<a:fontScheme name="DSP Butterworth">
<a:majorFont><a:latin typeface="Cambria"/><a:ea typeface=""/><a:cs typeface=""/></a:majorFont>
<a:minorFont><a:latin typeface="Calibri"/><a:ea typeface=""/><a:cs typeface=""/></a:minorFont>
</a:fontScheme>
<a:fmtScheme name="DSP Butterworth">
<a:fillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:fillStyleLst>
<a:lnStyleLst><a:ln w="6350"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="12700"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln><a:ln w="19050"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln></a:lnStyleLst>
<a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst>
<a:bgFillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:bgFillStyleLst>
</a:fmtScheme>
</a:themeElements><a:objectDefaults/><a:extraClrSchemeLst/>
</a:theme>"""

CLRMAP = ('<p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" '
          'accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" '
          'hlink="hlink" folHlink="folHlink"/>')


class Deck:
    def __init__(self, title, author="DSP lecture"):
        self.title = title
        self.author = author
        self.slides = []
        self.media = []           # (zip name, source path)
        self.body_font = "Calibri"
        self.head_font = "Cambria"
        self.code_font = "Courier New"

    def add_slide(self, bg=None):
        s = Slide(self, bg)
        self.slides.append(s)
        return s

    def add_media(self, path):
        for name, src in self.media:
            if src == path:
                return name
        name = f"image{len(self.media) + 1}.png"
        self.media.append((name, path))
        return name

    def save(self, filename):
        z = zipfile.ZipFile(filename, "w", zipfile.ZIP_DEFLATED)
        n = len(self.slides)
        over = [("/ppt/presentation.xml", f"{CT}.presentation.main+xml"),
                ("/ppt/slideMasters/slideMaster1.xml", f"{CT}.slideMaster+xml"),
                ("/ppt/slideLayouts/slideLayout1.xml", f"{CT}.slideLayout+xml"),
                ("/ppt/notesMasters/notesMaster1.xml", f"{CT}.notesMaster+xml"),
                ("/ppt/theme/theme1.xml", "application/vnd.openxmlformats-officedocument.theme+xml"),
                ("/ppt/theme/theme2.xml", "application/vnd.openxmlformats-officedocument.theme+xml"),
                ("/ppt/presProps.xml", f"{CT}.presProps+xml"),
                ("/ppt/viewProps.xml", f"{CT}.viewProps+xml"),
                ("/ppt/tableStyles.xml", f"{CT}.tableStyles+xml"),
                ("/docProps/core.xml", "application/vnd.openxmlformats-package.core-properties+xml"),
                ("/docProps/app.xml", "application/vnd.openxmlformats-officedocument.extended-properties+xml")]
        for i in range(1, n + 1):
            over.append((f"/ppt/slides/slide{i}.xml", f"{CT}.slide+xml"))
            over.append((f"/ppt/notesSlides/notesSlide{i}.xml", f"{CT}.notesSlide+xml"))
        ct = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
              '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="xml" ContentType="application/xml"/>'
              '<Default Extension="png" ContentType="image/png"/>'
              + "".join(f'<Override PartName="{p}" ContentType="{c}"/>' for p, c in over) + "</Types>")
        z.writestr("[Content_Types].xml", ct)

        def rels(items):
            return ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
                    f'<Relationships xmlns="{PKG_REL}">'
                    + "".join(f'<Relationship Id="{it[0]}" Type="{it[1]}" Target="{escape(it[2])}"'
                              + (' TargetMode="External"' if len(it) > 3 else "") + "/>" for it in items)
                    + "</Relationships>")

        z.writestr("_rels/.rels", rels([
            ("rId1", f"{REL}/officeDocument", "ppt/presentation.xml"),
            ("rId2", "http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties", "docProps/core.xml"),
            ("rId3", f"{REL}/extended-properties", "docProps/app.xml")]))
        z.writestr("docProps/core.xml",
                   '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
                   '<cp:coreProperties xmlns:cp="http://schemas.openxmlformats.org/package/2006/metadata/core-properties" '
                   'xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:dcterms="http://purl.org/dc/terms/" '
                   'xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">'
                   f'<dc:title>{escape(self.title)}</dc:title><dc:creator>{escape(self.author)}</dc:creator>'
                   '</cp:coreProperties>')
        z.writestr("docProps/app.xml",
                   '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
                   '<Properties xmlns="http://schemas.openxmlformats.org/officeDocument/2006/extended-properties">'
                   f'<Application>pptxlite</Application><Slides>{n}</Slides></Properties>')

        pres_rels = [("rId1", f"{REL}/slideMaster", "slideMasters/slideMaster1.xml"),
                     ("rId2", f"{REL}/notesMaster", "notesMasters/notesMaster1.xml"),
                     ("rId3", f"{REL}/theme", "theme/theme1.xml"),
                     ("rId4", f"{REL}/presProps", "presProps.xml"),
                     ("rId5", f"{REL}/viewProps", "viewProps.xml"),
                     ("rId6", f"{REL}/tableStyles", "tableStyles.xml")]
        sld_ids = ""
        for i in range(1, n + 1):
            pres_rels.append((f"rId{10 + i}", f"{REL}/slide", f"slides/slide{i}.xml"))
            sld_ids += f'<p:sldId id="{255 + i}" r:id="rId{10 + i}"/>'
        z.writestr("ppt/_rels/presentation.xml.rels", rels(pres_rels))
        z.writestr("ppt/presentation.xml",
                   f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:presentation {NS} saveSubsetFonts="1">'
                   '<p:sldMasterIdLst><p:sldMasterId id="2147483648" r:id="rId1"/></p:sldMasterIdLst>'
                   '<p:notesMasterIdLst><p:notesMasterId r:id="rId2"/></p:notesMasterIdLst>'
                   f'<p:sldIdLst>{sld_ids}</p:sldIdLst>'
                   f'<p:sldSz cx="{emu(W_IN)}" cy="{emu(H_IN)}"/><p:notesSz cx="6858000" cy="9144000"/>'
                   '</p:presentation>')
        z.writestr("ppt/presProps.xml", f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:presentationPr {NS}/>')
        z.writestr("ppt/viewProps.xml", f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:viewPr {NS}/>')
        z.writestr("ppt/tableStyles.xml",
                   '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
                   '<a:tblStyleLst xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
                   'def="{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}"/>')
        z.writestr("ppt/theme/theme1.xml", THEME)
        z.writestr("ppt/theme/theme2.xml", THEME)

        z.writestr("ppt/slideMasters/slideMaster1.xml",
                   f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:sldMaster {NS}><p:cSld>'
                   '<p:bg><p:bgRef idx="1001"><a:schemeClr val="bg1"/></p:bgRef></p:bg>'
                   f'<p:spTree>{GRP}</p:spTree></p:cSld>{CLRMAP}'
                   '<p:sldLayoutIdLst><p:sldLayoutId id="2147483649" r:id="rId1"/></p:sldLayoutIdLst>'
                   '<p:txStyles><p:titleStyle/><p:bodyStyle/><p:otherStyle/></p:txStyles></p:sldMaster>')
        z.writestr("ppt/slideMasters/_rels/slideMaster1.xml.rels", rels([
            ("rId1", f"{REL}/slideLayout", "../slideLayouts/slideLayout1.xml"),
            ("rId2", f"{REL}/theme", "../theme/theme1.xml")]))
        z.writestr("ppt/slideLayouts/slideLayout1.xml",
                   f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:sldLayout {NS} type="blank" preserve="1">'
                   f'<p:cSld name="Blank"><p:spTree>{GRP}</p:spTree></p:cSld>'
                   '<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>')
        z.writestr("ppt/slideLayouts/_rels/slideLayout1.xml.rels", rels([
            ("rId1", f"{REL}/slideMaster", "../slideMasters/slideMaster1.xml")]))

        z.writestr("ppt/notesMasters/notesMaster1.xml",
                   f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:notesMaster {NS}><p:cSld>'
                   '<p:bg><p:bgRef idx="1001"><a:schemeClr val="bg1"/></p:bgRef></p:bg>'
                   f'<p:spTree>{GRP}'
                   '<p:sp><p:nvSpPr><p:cNvPr id="2" name="Slide Image Placeholder 1"/><p:cNvSpPr><a:spLocks noGrp="1" noRot="1" noChangeAspect="1"/></p:cNvSpPr>'
                   '<p:nvPr><p:ph type="sldImg" idx="2"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x="381000" y="685800"/>'
                   '<a:ext cx="6096000" cy="3429000"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom><a:noFill/>'
                   '<a:ln w="12700"><a:solidFill><a:prstClr val="black"/></a:solidFill></a:ln></p:spPr></p:sp>'
                   '<p:sp><p:nvSpPr><p:cNvPr id="3" name="Notes Placeholder 2"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr>'
                   '<p:nvPr><p:ph type="body" sz="quarter" idx="1"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x="685800" y="4343400"/>'
                   '<a:ext cx="5486400" cy="4114800"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>'
                   '<p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:endParaRPr lang="en-US"/></a:p></p:txBody></p:sp>'
                   f'</p:spTree></p:cSld>{CLRMAP}</p:notesMaster>')
        z.writestr("ppt/notesMasters/_rels/notesMaster1.xml.rels", rels([
            ("rId1", f"{REL}/theme", "../theme/theme2.xml")]))

        for name, src in self.media:
            with open(src, "rb") as f:
                z.writestr(f"ppt/media/{name}", f.read())

        for i, s in enumerate(self.slides, 1):
            z.writestr(f"ppt/slides/slide{i}.xml", s.xml())
            items = [("rId1", f"{REL}/slideLayout", "../slideLayouts/slideLayout1.xml")]
            items += [(rid, f"{REL}/image", f"../media/{m}") for rid, m in s.images]
            items += [(rid, f"{REL}/hyperlink", url, "External") for rid, url in s.links]
            items.append((f"rId{len(s.images) + 2}", f"{REL}/notesSlide", f"../notesSlides/notesSlide{i}.xml"))
            z.writestr(f"ppt/slides/_rels/slide{i}.xml.rels", rels(items))
            note_paras = "".join(
                f'<a:p><a:r><a:rPr lang="en-US" dirty="0"/><a:t>{escape(line)}</a:t></a:r></a:p>'
                for line in (s.notes or "").split("\n")) or '<a:p><a:endParaRPr lang="en-US"/></a:p>'
            z.writestr(f"ppt/notesSlides/notesSlide{i}.xml",
                       f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<p:notes {NS}><p:cSld><p:spTree>{GRP}'
                       '<p:sp><p:nvSpPr><p:cNvPr id="2" name="Slide Image Placeholder 1"/><p:cNvSpPr><a:spLocks noGrp="1" noRot="1" noChangeAspect="1"/></p:cNvSpPr>'
                       '<p:nvPr><p:ph type="sldImg"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x="381000" y="685800"/>'
                       '<a:ext cx="6096000" cy="3429000"/></a:xfrm></p:spPr></p:sp>'
                       '<p:sp><p:nvSpPr><p:cNvPr id="3" name="Notes Placeholder 2"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr>'
                       '<p:nvPr><p:ph type="body" idx="1"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x="685800" y="4343400"/>'
                       '<a:ext cx="5486400" cy="4114800"/></a:xfrm></p:spPr>'
                       f'<p:txBody><a:bodyPr/><a:lstStyle/>{note_paras}</p:txBody></p:sp>'
                       '</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>')
            z.writestr(f"ppt/notesSlides/_rels/notesSlide{i}.xml.rels", rels([
                ("rId1", f"{REL}/notesMaster", "../notesMasters/notesMaster1.xml"),
                ("rId2", f"{REL}/slide", f"../slides/slide{i}.xml")]))
        z.close()
