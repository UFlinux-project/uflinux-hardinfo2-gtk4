#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
    Regenerate the Keywords[language] lines of hardinfo2.desktop.cmake.

    The desktop entry is a configure_file template, so its localised keys are
    text in the template, not gettext output. To cover every language the entry
    already localises Name and Comment in, the keywords are taken from the
    translations of these UI nouns in the po catalogs of the same release:

        System Hardware Processor Memory Network Sensors Devices Display Benchmark

    A localised Keywords list is added to the untranslated one instead of
    replacing it, so technical words like linux, cpu or usb stay in the master
    Keywords= line and only the words a translator wrote are listed here.

    Generated lines live between the BEGIN/END markers; a Keywords[] line outside
    of them was written by a translator, is kept as it is, and keeps its language
    from being generated.

    Usage: tools/update-desktop-keywords.py [po-directory] [template]
"""
import gettext
import io
import os
import re
import subprocess
import sys

BEGIN = "# Generated keywords, see tools/update-desktop-keywords.py"
END = "# End generated keywords"
MSGIDS = ["System", "Hardware", "Processor", "Memory", "Network",
          "Sensors", "Devices", "Display", "Benchmark"]
MAXLEN = 40
KEY = re.compile(r"^Keywords\[([^]]+)\]=")


def catalog(path):
    """Compiled catalog, so msgfmt drops fuzzy and untranslated entries."""
    done = subprocess.run(["msgfmt", "-o", "-", path], capture_output=True)
    if done.returncode != 0:
        return None
    try:
        return gettext.GNUTranslations(io.BytesIO(done.stdout))
    except (OSError, ValueError):
        return None


def keywords(cat):
    """Translated UI nouns of one catalog, as desktop keyword list items."""
    terms = []
    for msgid in MSGIDS:
        term = " ".join(cat.gettext(msgid).split())
        if term == msgid or not term or len(term) > MAXLEN:
            continue
        for char in ";[]\\":
            term = term.replace(char, " ")
        if term not in terms:
            terms.append(term)
    return terms


def main():
    podir = sys.argv[1] if len(sys.argv) > 1 else "po"
    template = sys.argv[2] if len(sys.argv) > 2 else "hardinfo2.desktop.cmake"
    with open(template, encoding="utf-8") as fh:
        lines = fh.read().splitlines()

    # Lines the generator owns: the markers and everything between them.
    owned = set()
    if BEGIN in lines and END in lines:
        begin, end = lines.index(BEGIN), lines.index(END)
        owned = set(range(begin, end + 1))
    hand = [l for i, l in enumerate(lines) if KEY.match(l) and i not in owned]
    hand_langs = {KEY.match(l).group(1) for l in hand}
    master = [l for l in lines if l.startswith("Keywords=")]
    if not master:
        sys.exit("%s has no Keywords= line" % template)
    rest = [l for i, l in enumerate(lines) if i not in owned and not KEY.match(l)]

    # Only the languages the entry already localises Comment= for.
    wanted = [l for l in re.findall(r"^Comment\[([^\]]+)\]=", "\n".join(lines), re.M)
              if l not in hand_langs]
    generated = []
    for lang in wanted:
        cat = catalog(os.path.join(podir, lang + ".po"))
        if cat is None:
            print("skipped %s: catalog does not compile" % lang, file=sys.stderr)
            continue
        terms = keywords(cat)
        if not terms:
            print("skipped %s: no usable keyword" % lang, file=sys.stderr)
            continue
        generated.append("Keywords[%s]=%s;" % (lang, ";".join(terms)))

    out = []
    for line in rest:
        out.append(line)
        if line.startswith("Keywords="):
            out += sorted(hand) + [BEGIN] + sorted(generated) + [END]
    with open(template, "w", encoding="utf-8") as fh:
        fh.write("\n".join(out) + "\n")
    print("%d generated, %d hand maintained keywords in %s (%d languages localise Comment)"
          % (len(generated), len(hand), template, len(wanted) + len(hand_langs)))


if __name__ == "__main__":
    main()
