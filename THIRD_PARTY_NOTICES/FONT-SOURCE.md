# ADI-OS Boot Screen Font

The boot screen uses a generated 8x16 pixel font bitmap.

Source font:
- DejaVu Sans Mono
- Based on the Bitstream Vera font family.

Generation:
- Generated using tools/genfont.py.
- Uses Python Pillow to rasterize glyphs.
- Includes ASCII characters 32 through 126.
- Output: kernel/src/font8x16.h.

The generated bitmap is distributed with ADI-OS.
The source font is subject to its applicable third-party license.

See DEJAVU-FONTS-LICENSE.html for the license terms.

The font bitmap is not claimed as an independently
created typeface by the ADI-OS project.
