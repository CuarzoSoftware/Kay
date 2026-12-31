#!/usr/bin/env python3
"""Makes src/CZ/AK/AKEmojiData.cpp: the emojis of AKEmojiCatalog, with their names and keywords.

    scripts/emoji/generate.py emoji-test.txt annotations/en.xml annotationsDerived/en.xml

The first file comes from https://unicode.org/Public/<version>/emoji/, the others from CLDR's common
folder (Fedora: cldr-emoji-annotation). Run it again when a new version of Unicode adds emojis: those
the system's font doesn't have aren't shown.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

TONES = [0x1F3FB, 0x1F3FC, 0x1F3FD, 0x1F3FE, 0x1F3FF]
# The categories, in macOS's order
CATEGORIES = [
    ("Smileys & People", ["Smileys & Emotion", "People & Body"]),
    ("Animals & Nature", ["Animals & Nature"]),
    ("Food & Drink", ["Food & Drink"]),
    ("Activity", ["Activities"]),
    ("Travel & Places", ["Travel & Places"]),
    ("Objects", ["Objects"]),
    ("Symbols", ["Symbols"]),
    ("Flags", ["Flags"]),
]


def plain(cps):
    return tuple(c for c in cps if c != 0xFE0F and c not in TONES)


def text(cps):
    return "".join(map(chr, cps))


def main():
    test, *annotations = sys.argv[1:]
    keywords = {}

    for path in annotations:
        for a in ET.parse(path).getroot().iter("annotation"):
            if a.get("type") != "tts" and a.text:
                keywords[a.get("cp").replace("\uFE0F", "")] = [k.strip().lower() for k in a.text.split("|")]

    groups, toned, group, version = {}, {}, None, ""

    for line in open(test, encoding="utf-8"):
        if line.startswith("# Version:"):
            version = line.split(":")[1].strip()
        elif line.startswith("# group:"):
            group = line.split(":")[1].strip()
        elif m := re.match(r"([0-9A-F ]+?)\s*; fully-qualified\s*# \S+ E(\d+)\.(\d+) (.+)", line):
            cps = [int(c, 16) for c in m[1].split()]
            used = {c for c in cps if c in TONES}

            if not used:
                groups.setdefault(group, []).append((cps, int(m[2]) * 10 + int(m[3]), m[4].strip().lower()))
            elif len(used) == 1:
                toned.setdefault(plain(cps), {})[used.pop()] = cps

    out = [
        "// Made by scripts/emoji/generate.py: don't edit it.",
        f"// Emoji {version}. Data from Unicode's emoji-test.txt and CLDR's annotations,",
        "// © Unicode, Inc., under the Unicode License v3 (https://www.unicode.org/license.txt).",
        "",
        "namespace CZ",
        "{",
        "    // Per category: its title, and a line for each emoji with the version that added it (x10), the emoji,",
        "    // the same with \\x01 where its skin tone goes (empty if it has none), its name and its keywords (|)",
        "    extern const char *const AKEmojiData[][2];",
        "    const char *const AKEmojiData[][2]",
        "    {",
    ]
    count = 0

    for title, names in CATEGORIES:
        out.append(f'        {{ "{title}",')

        for name in names:
            for cps, since, label in groups[name]:
                template = ""

                if variants := toned.get(plain(cps)):
                    template = text(variants[TONES[0]]).replace(chr(TONES[0]), "\x01")
                    for tone in TONES:
                        assert template.replace("\x01", chr(tone)) == text(variants[tone]), label

                words = [k for k in keywords.get(text(cps).replace("\uFE0F", ""), []) if k != label]
                fields = "\t".join([str(since), text(cps), template, label, "|".join(words)])
                escaped = fields.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t")
                # Octal: it ends after three digits, whatever follows
                out.append('            "' + escaped.replace("\x01", "\\001") + '\\n"')
                count += 1

        out.append("        },")

    out += ["        { nullptr, nullptr }", "    };", "}", ""]
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../src/CZ/AK/AKEmojiData.cpp")
    open(path, "w", encoding="utf-8").write("\n".join(out))
    print(f"{count} emojis, {sum(len(l) for l in out) // 1024} KiB")


main()
