# make           build ./mathboard-overlay for this computer
# make pardus    build ./mathboard-overlay-pardus, which also runs on Pardus 23 (glibc 2.36) and newer
# make dist      dist/mathboard-overlay: the Pardus build as one file to copy to a school PC and run (no install)
# make test      check the ink and shape ports against Mathboard's ink.js and shapes.js (needs node)
CFLAGS ?= -O2
WARN = -Wall -Wextra -Wno-unused-result -Wno-missing-field-initializers
SRC = overlay.c ink.c raster.c icons.c shapes.c text.c pngfile.c portal.c
LIBS = -lX11 -lXext -lXi -lXrandr -lfreetype -lfontconfig -lz -ldl -lm
FT = $(shell pkg-config --cflags freetype2 2>/dev/null || echo -I/usr/include/freetype2)
COMPAT ?= $(HOME)/Desktop/C/pardus/compat.h
MAX_GLIBC = 2.36

mathboard-overlay: $(SRC) ink.h raster.h icons.h icon-data.h shapes.h text.h pngfile.h portal.h app-icon.h
	$(CC) -std=gnu11 $(CFLAGS) $(WARN) $(FT) -o $@ $(SRC) $(LIBS)

# Pins glibc symbols to their pre-2.37 versions (see ~/Desktop/C/pardus), then checks the result
# (check-glibc.sh deletes the binary if it would need a newer glibc).
mathboard-overlay-pardus: Makefile $(SRC) ink.h raster.h icons.h icon-data.h shapes.h text.h pngfile.h portal.h app-icon.h $(COMPAT)
	$(CC) -std=gnu11 $(CFLAGS) $(WARN) $(FT) -include $(COMPAT) -U_FORTIFY_SOURCE -static-libgcc -no-pie -s -o $@ $(SRC) $(LIBS)
	./check-glibc.sh $@ $(MAX_GLIBC)
pardus: mathboard-overlay-pardus

dist: mathboard-overlay-pardus
	mkdir -p dist
	cp mathboard-overlay-pardus dist/mathboard-overlay
	chmod 755 dist/mathboard-overlay
	@echo "dist/mathboard-overlay: copy it to the school PC and run it (double-click, or ./mathboard-overlay)"

# Mathboard's icons, from its index.html (kept in the repository, so building doesn't need it).
icon-data.h: gen-icons.sh $(wildcard ../index.html)
	./gen-icons.sh ../index.html > $@

# The app's icon, for its apps-menu entry (kept in the repository too).
app-icon.h: $(wildcard ../icons/app.svg)
	{ echo '// Generated from ../icons/app.svg by the Makefile. Do not edit.'; echo 'static const char APP_ICON_SVG[] ='; \
	  sed 's/\\/\\\\/g; s/"/\\"/g; s/^/  "/; s/$$/\\n"/' ../icons/app.svg; echo ';'; } > $@

tests/inktest: tests/inktest.c ink.c raster.c ink.h raster.h
	$(CC) -std=gnu11 $(CFLAGS) $(WARN) -o $@ tests/inktest.c ink.c raster.c -lm
tests/shapetest: tests/shapetest.c shapes.c raster.c shapes.h raster.h
	$(CC) -std=gnu11 $(CFLAGS) $(WARN) -o $@ tests/shapetest.c shapes.c raster.c -lm
tests/fountain: tests/fountain.c ink.c raster.c ink.h raster.h
	$(CC) -std=gnu11 $(CFLAGS) $(WARN) -o $@ tests/fountain.c ink.c raster.c -lm
test: tests/inktest tests/shapetest tests/fountain
	./tests/fountain
	node tests/compare.mjs
	node tests/compare-shapes.mjs

clean:
	$(RM) -r dist
	$(RM) mathboard-overlay mathboard-overlay-pardus tests/inktest tests/shapetest tests/fountain
.PHONY: pardus dist test clean
