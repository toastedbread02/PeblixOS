#!/usr/bin/env python3
"""Cuts the logo into parts for the boot splash. Run from the repo root; output is committed."""
from PIL import Image, ImageDraw, ImageFont
T = 'boot/plymouth/peblix/'
logo = Image.open('assets/logo.png').convert('RGBA')
logo.putalpha(logo.getchannel('A').point(lambda a: 0 if a < 24 else a))   # drop faint speckles
# the source art has the old wordmark: replace it with the new name in Pebble Sans
logo.paste((0, 0, 0, 0), (0, 760, logo.width, logo.height))
font = ImageFont.truetype('rootfs/usr/share/fonts/truetype/pebble/PebbleSans.ttf', 150)
ImageDraw.Draw(logo).text((logo.width // 2 + 2, 940), 'PeblixOS', (212, 250, 253, 255), font, anchor='ms')
def cut(box, height, name):
    im = logo.crop(box); im = im.crop(im.getbbox())
    im.resize((round(im.width*height/im.height), height), Image.LANCZOS).save(T + name)
cut((300, 80, 1240, 750), 360, 'pebble.png')
cut((300, 760, 1240, 960), 80, 'word.png')
ring = Image.new('RGBA', (1600, 400)); ImageDraw.Draw(ring).ellipse((8, 8, 1591, 391), outline=(150, 232, 240, 255), width=14)
ring.resize((800, 200), Image.LANCZOS).save(T + 'ring.png')
dot = Image.new('RGBA', (80, 80)); ImageDraw.Draw(dot).ellipse((0, 0, 79, 79), fill=(212, 250, 253, 255))
dot.resize((20, 20), Image.LANCZOS).save(T + 'dot.png')
logo.crop(logo.getbbox()).resize((220, 152), Image.LANCZOS).save('boot/grub/logo.png')
Image.new('RGB', (64, 64), (14, 20, 24)).save('boot/grub/bg.png')
