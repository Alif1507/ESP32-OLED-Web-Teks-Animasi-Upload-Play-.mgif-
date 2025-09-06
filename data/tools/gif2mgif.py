from PIL import Image, ImageSequence
import sys, struct
W,H=128,64
MAGIC=b'MGIF1'
def frame_to_buf(img):
    img = img.convert('L').resize((W,H)).convert('1')
    b = bytearray(W*(H//8))
    for page in range(H//8):
        for x in range(W):
            byte=0
            for bit in range(8):
                y=page*8+bit
                if img.getpixel((x,y))==255: byte|=(1<<bit)
            b[page*W+x]=byte
    return bytes(b)

if len(sys.argv)<3:
    print("Usage: python gif2mgif.py in.gif out.mgif"); sys.exit(1)
im = Image.open(sys.argv[1])
frames, delays = [], []
for fr in ImageSequence.Iterator(im):
    frames.append(fr.copy())
    delays.append(int(fr.info.get('duration',80)))

with open(sys.argv[2],'wb') as f:
    f.write(MAGIC)
    f.write(struct.pack('<HHH', W, H, len(frames)))
    for fr,d in zip(frames,delays):
        f.write(frame_to_buf(fr))
        f.write(struct.pack('<H', max(20, min(2000, d))))
print("Wrote", sys.argv[2], "frames:", len(frames))
