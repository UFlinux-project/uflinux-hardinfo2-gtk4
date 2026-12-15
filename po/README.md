# Translating UFlinux

English source text is the fallback. Maintain UTF-8 PO catalogs alongside the
application. Use GNU gettext with Rust support for extraction.

Run these commands from a catalog directory in this repository. The available
directories are po.

    make pot
    # For a new language, replace fr with its locale code.
    msginit --locale=fr --input="$(ls *.pot)" --output-file=fr.po
    # After source changes, merge existing work and review fuzzy entries.
    make update
    make check
    make install DESTDIR="$(mktemp -d)"

Edit msgstr fields, preserving placeholders, command options, keyboard
mnemonics and trailing semicolons in desktop keywords. Keep all plural forms
required by the language. Czech uses three forms (1, 2–4, other). The build
checks all catalogs and requires a complete Czech translation of the template.
Commit the PO and POT files. Compiled MO files belong in the package.

Use the existing C gettext macros and CMake installation paths. The domain
remains hardinfo2. The original upstream notes follow for reference.

Translators
===========

Before starting translation of the words/texts, that we have in the program, the po files
needs to be updated
 - cd po            (Always be in the po folder)
 - ./updatepo.sh    (Updates po from source code and shows status)

When done the .po files are ready to be changed, thanx for helping with translation.


Status
------
This is an example of status of the different languages including your own after
editing - use the ./updatepo.sh

hardinfo2.pot now has 1399 strings (no change), with 71 c-format strings

- [x] da.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] de.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] es.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] fr.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] hu.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] ka.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] ko.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] pt_BR.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] pt.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] ru.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] sv.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] tr.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] ua.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)
- [x] zh_CN.po : (0 / 1399 remain untranslated, needs work/fuzzy: 0)

Needs work/fuzzy typically has to do with spaces/periods at begin/end of translation.


Editing
-------
Use the poedit program installed by:
 - apt install poedit  (Debian flavours)
 - yum install poedit  (Redhat flavours)

Start the program:
 - poedit ./xx.po   (xx=LANGUAGE-2LETTER-SMALL-CAPS)

NOTE: In poedit please only do translation and use find, validate and save.


New Language
------------
 - cp NEW xx.po  (xx=LANGUAGE-2LETTER-SMALL-CAPS)
 - emacs ./xx.po    (edit the empty po and change all CHANGE-* accordingly)
 - ./updatepo.sh    (updates the po with all the words/text we have in the program and shows status)
 - ready to edit - see above


Backup and Commit to GitHub
---------------------------
 - git add xx.po    (If you have made a new language translation)
 - git commit xx.po (Just commit your changed translation file to local repo)
 - git push         (Push it to github)

It is better to make a git push too much than loose all your great work.
Update gettext translation files.
