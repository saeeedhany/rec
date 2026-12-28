import html
import re
from pathlib import Path

HERE = Path(__file__).parent
ROOT = HERE.parent
OUT = ROOT / "docs"

PAGES = [
    ("install", "Install", "Use", "Install rec on Arch, Debian, Ubuntu, Fedora and other systems, and set up its shortcuts."),
    ("guide", "Guide", "Use", "Every feature of rec, how it behaves and how to use it."),
    ("problems", "Problems", "Use", "What to do when rec does not work as expected."),
    ("rec.1", "rec(1)", "Reference", "The manual page of rec: every command, file and exit status."),
    ("rec-config.5", "rec-config(5)", "Reference", "Every setting in config.h, with its default."),
    ("internals", "Internals", "Reference", "How rec works inside, and how to change it."),
]

KEYS = [
    ["q", "w", "e", ("r", "full", "record"), "t", "y", "u", "i", ("o", "app", "sound"), ("p", "pause", "control")],
    [("a", "sound", "record"), ("s", "stop", "control"), ("d", "draw", "show"), "f", "g", "h", "j", ("k", "keys", "show"), ("l", "last", "record")],
    [("z", "zoom", "show"), "x", ("c", "clicks", "show"), ("v", "save", "replay"), ("b", "replay", "replay"), "n", ("m", "mic", "sound")],
]

GUIDE = {
    "full": "a-monitor", "app": "sound-from-one-app", "pause": "stop-pause-and-limit", "sound": "only-sound",
    "stop": "stop-pause-and-limit", "draw": "draw-on-the-screen", "keys": "show-keys-and-clicks", "last": "the-same-as-before",
    "zoom": "zoom-in", "clicks": "show-keys-and-clicks", "save": "instant-replay", "replay": "instant-replay", "mic": "microphone",
}


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def words(line):
    out, i = [], 0
    while i < len(line):
        if line[i] == " ":
            i += 1
            continue
        word = ""
        if line[i] == '"':
            i += 1
            while i < len(line):
                if line[i] == '"':
                    if line[i + 1:i + 2] == '"':
                        word += '"'
                        i += 2
                        continue
                    i += 1
                    break
                word += line[i]
                i += 1
        else:
            while i < len(line) and line[i] != " ":
                word += line[i]
                i += 1
        out.append(word)
    return out


def plain(text):
    for old, new in (("\\-", "-"), ("\\e", "\0"), ("\\~", "\u00a0"), ("\\&", "")):
        text = text.replace(old, new)
    return html.escape(text.replace("\0", "\\"), quote=False)


def styled(line):
    macro, _, rest = line[1:].partition(" ")
    if macro not in ("B", "I", "BR", "RB", "BI", "IB", "IR", "RI"):
        raise SystemExit(f"unknown macro: {line}")
    parts = words(rest)
    if len(macro) == 1:
        parts = [" ".join(parts)]
    out = ""
    for i, part in enumerate(parts):
        kind = macro[i % len(macro)]
        text = plain(part)
        out += {"B": f"<b>{text}</b>", "I": f"<i>{text}</i>", "R": text}[kind]
    out = re.sub(r"</b><b>|</i><i>", "", out)
    out = re.sub(r"<b>(rec|rec-config)</b>\((\d)\)", r'<a href="\1.\2.html"><b>\1</b>(\2)</a>', out)
    return re.sub(r"<i>(https://[^<]+)</i>", r'<a href="\1">\1</a>', out)


def manual(path):
    out, para, levels = [], [], [False]
    head = []
    pending = example = False

    def flush():
        if para:
            text = "\n".join(para).replace("<br>\n", "<br>")
            out.append(f"<p>{text}</p>")
            para.clear()

    def close():
        flush()
        if levels[-1]:
            out.append("</dd></dl>")
            levels[-1] = False

    for line in path.read_text().splitlines():
        if example:
            if line == ".EE":
                out.append("</code></pre>")
                example = False
            else:
                tail = "" if out[-1].endswith("<code>") else "\n"
                out[-1] += tail + plain(re.sub(r"^    ", "", line))
            continue
        if pending:
            text = styled(line) if line.startswith(".") else plain(line)
            name = re.sub(r"<[^>]+>", "", text).split(" = ")[0]
            mark = f' id="{slug(name)}"' if len(levels) == 1 else ""
            out.append(f"<dt{mark}>{text}</dt><dd>")
            pending = False
            continue
        macro = line.split(" ")[0]
        if macro == ".TH":
            head = words(line[4:])
        elif macro in (".SH", ".SS"):
            close()
            text = plain(line[4:])
            text = text.capitalize() if macro == ".SH" else text
            tag = "h2" if macro == ".SH" else "h3"
            out.append(f'<{tag} id="{slug(text)}">{text}</{tag}>')
        elif macro == ".TP":
            flush()
            out.append("</dd>" if levels[-1] else "<dl>")
            levels[-1] = True
            pending = True
        elif macro == ".PP":
            close()
        elif macro == ".IP":
            flush()
        elif macro == ".RS":
            flush()
            levels.append(False)
        elif macro == ".RE":
            close()
            levels.pop()
        elif macro == ".EX":
            flush()
            out.append("<pre><code>")
            example = True
        elif macro == ".br":
            para.append("<br>")
        elif line.startswith("."):
            para.append(styled(line))
        else:
            para.append(plain(line))
    close()
    name = f"{head[0]}({head[1]})"
    bar = f'<div class="manbar"><span>{name}</span><span>{head[4]}</span><span>{name}</span></div>'
    foot = f'<div class="manbar foot"><span>{head[3]}</span><span>{head[2]}</span><span>{name}</span></div>'
    return bar + "\n" + "\n".join(out) + "\n" + foot


def keyboard():
    rows = []
    for row in KEYS:
        out = ""
        for key in row:
            if isinstance(key, str):
                out += f'<span class="key" aria-hidden="true">{key}</span>'
                continue
            letter, name, group = key
            out += (f'<a class="key on {group}" href="guide.html#{GUIDE[name]}" data-show="{name}" data-key="{letter}">'
                    f'<b>{letter}</b><span>{name}</span></a>')
        rows.append(f'<div class="keys">{out}</div>')
    return "\n".join(rows)


def contents(body):
    heads = re.findall(r'<h2 id="([^"]+)">(.*?)</h2>', body)
    return "".join(f'<li><a href="#{i}">{t}</a></li>' for i, t in heads)


def sidebar(current, toc):
    out, group = [], None
    for name, title, kind, _ in PAGES:
        if kind != group:
            out.append(("</ul>" if group else "") + f"<h2>{kind}</h2><ul>")
            group = kind
        here = ' aria-current="page"' if name == current else ""
        inner = f'<ul class="inner">{toc}</ul>' if here else ""
        out.append(f'<li><a href="{name}.html"{here}>{title}</a>{inner}</li>')
    return "\n".join(out) + "</ul>"


def turn(i):
    out = ""
    for step, label in ((-1, "Previous"), (1, "Next")):
        if 0 <= i + step < len(PAGES):
            name, title = PAGES[i + step][:2]
            out += f'<a class="{label.lower()}" href="{name}.html"><span>{label}</span>{title}</a>'
    return out


def fill(name, fields):
    text = (HERE / name).read_text()
    return re.sub(r"\{\{(\w+)\}\}", lambda m: fields[m[1]], text)


def main():
    (OUT / "index.html").write_text(fill("home.html", {"keyboard": keyboard(), "bar": fill("bar.html", {"toggle": ""})}))
    toggle = (HERE / "toggle.html").read_text()
    for i, (name, title, _, about) in enumerate(PAGES):
        source = ROOT / "man" / name
        if source.exists():
            body = manual(source)
        else:
            body = (HERE / f"{name}.html").read_text()
            body = re.sub(r"<h([23])>(.*?)</h\1>", lambda m: f'<h{m[1]} id="{slug(m[2])}">{m[2]}</h{m[1]}>', body)
        toc = contents(body)
        fields = {
            "title": f"{title}: rec",
            "about": about,
            "bar": fill("bar.html", {"toggle": toggle}),
            "nav": sidebar(name, toc),
            "toc": toc,
            "turn": turn(i),
            "body": body,
            "kind": "man" if source.exists() else "page",
        }
        (OUT / f"{name}.html").write_text(fill("frame.html", fields))
    for name in ("site.css", "site.js"):
        (OUT / name).write_text((HERE / name).read_text())


main()
