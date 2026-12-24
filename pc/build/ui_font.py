"""Generate proportional desktop labels alongside the fixed-width text grid."""
from pathlib import Path
from PIL import Image, ImageFont, ImageDraw


def add_ui_font(output, source):
    mono = Path(source)
    # Use the companion face when building from the documented DejaVu pair.
    # A standalone custom font remains sufficient for a self-contained build.
    other = mono.with_name('DejaVuSans.ttf')
    face = other if mono.name == 'DejaVuSansMono.ttf' and other.is_file() else mono
    font = ImageFont.truetype(str(face), 14, layout_engine=ImageFont.Layout.BASIC)
    output.write('static const unsigned char uiGlyph[322][325]={\n')
    for index in range(322):
        ch = chr(1025 if index == 320 else index if index < 256 else index+784)
        mask = Image.new('L', (18, 18))
        ImageDraw.Draw(mask).text((0, 1), ch, fill=255, font=font)
        advance = max(1, min(18, round(font.getlength(ch))))
        output.write('{%d,' % advance + ','.join(map(str, mask.tobytes())) + '},\n')
    output.write('};\n')
