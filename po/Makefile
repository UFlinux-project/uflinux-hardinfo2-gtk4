DOMAIN = hardinfo2
LOCALEDIR ?= /usr/share/locale
POS := $(sort $(wildcard *.po))
.PHONY: pot update check install $(DOMAIN).pot
pot: $(DOMAIN).pot
$(DOMAIN).pot:
	# The EDID reader is vendored under deps/ but it is compiled into the binary and the
	# monitor panel prints its descriptions of descriptor blocks, audio formats and speaker
	# allocations, so its strings have to reach the catalogs. The rest of deps/ holds no
	# user-facing text, which is why this names the one file instead of the tree.
	xgettext --from-code=UTF-8 --package-name=$(DOMAIN) --add-comments=Translators: --no-location -k_ -kN_ -kC_:1c,2 -kNC_:1c,2 -o $@ $$(find ../shell ../modules ../hardinfo2 ../includes -name "*.c" -o -name "*.h" | LC_ALL=C sort) ../deps/sysobj_early/src/util_edid.c
	sed -i '/^"POT-Creation-Date:/d' $@
update: pot
	@set -e; for po in $(POS); do msgmerge -U --backup=none "$$po" $(DOMAIN).pot; done
check:
	@set -e; while read -r locale; do \
	  case "$$locale" in \#*|"") continue;; esac; test -f "$$locale.po"; \
	done < GNOME-LINGUAS
	@set -e; for po in $(POS); do msgfmt --check -o /dev/null "$$po"; done
	@msgcmp cs.po $(DOMAIN).pot
install: check
	@set -e; for po in $(POS); do \
	  dir="$(DESTDIR)$(LOCALEDIR)/$${po%.po}/LC_MESSAGES"; \
	  mkdir -p "$$dir"; msgfmt "$$po" -o "$$dir/$(DOMAIN).mo"; \
	done
