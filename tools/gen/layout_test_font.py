#!/usr/bin/env python3
"""Builds the tiny TrueType font tests/render_tests.cpp embeds: a .notdef with no outline, 500 units
wide (1000 per em), and no other glyph, so every character draws nothing and is half the size wide.
Needs fontTools.
    tools/gen/layout_test_font.py <out.ttf>"""
import io, sys
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
fb = FontBuilder(1000, isTTF=True)
fb.setupGlyphOrder([".notdef"])
fb.setupCharacterMap({})
fb.setupGlyf({".notdef": TTGlyphPen(None).glyph()})
fb.setupHorizontalMetrics({".notdef": (500, 0)})
fb.setupHorizontalHeader(ascent=800, descent=-200)
fb.updateHead(created=0, modified=0)  # the same bytes every time
fb.font.recalcTimestamp = False
buf = io.BytesIO(); fb.save(buf); data = buf.getvalue()
open(sys.argv[1], 'wb').write(data)
print(len(data), 'bytes')
