# Regenerates the test PDFs in native/tests/data (they are committed). Needs: pip install pypdf
# Run from the repo root:  python native/tests/make_fixtures.py
import io
import os
from pypdf import PdfReader, PdfWriter

OUT = os.path.join(os.path.dirname(__file__), 'data')


def plain(pages=3):
    objects = ['<< /Type /Catalog /Pages 2 0 R >>']
    kids = ' '.join(f'{4 + 2 * i} 0 R' for i in range(pages))
    objects.append(f'<< /Type /Pages /Kids [{kids}] /Count {pages} >>')
    objects.append('<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>')
    for i in range(pages):
        extra = ('/Annots [<< /Type /Annot /Subtype /Link /Rect [72 640 300 660] '
                 '/A << /S /URI /URI (https://example.com/) >> >>]') if i == 0 else ''
        objects.append(f'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] '
                       f'/Resources << /Font << /F1 3 0 R >> >> /Contents {5 + 2 * i} 0 R {extra} >>')
        text = f'BT /F1 24 Tf 72 700 Td (Sample page {i + 1}) Tj 0 -50 Td (the quick brown fox{" zebra" if i == 2 else ""}) Tj ET'
        objects.append(f'<< /Length {len(text)} >>\nstream\n{text}\nendstream')
    out = io.BytesIO()
    out.write(b'%PDF-1.7\n')
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(out.tell())
        out.write(f'{number} 0 obj\n{body}\nendobj\n'.encode('latin-1'))
    xref = out.tell()
    out.write(f'xref\n0 {len(objects) + 1}\n0000000000 65535 f \n'.encode())
    for o in offsets:
        out.write(f'{o:010d} 00000 n \n'.encode())
    out.write(f'trailer\n<< /Size {len(objects) + 1} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n'.encode())
    return out.getvalue()


def encrypted(data, user, name):
    writer = PdfWriter()
    writer.append(PdfReader(io.BytesIO(data)))
    writer.add_outline_item('Second page', 1)
    writer.encrypt(user_password=user, owner_password='owner', algorithm='RC4-128')
    writer.write(os.path.join(OUT, name))


os.makedirs(OUT, exist_ok=True)
data = plain()
writer = PdfWriter()
writer.append(PdfReader(io.BytesIO(data)))
writer.add_outline_item('Second page', 1)
writer.write(os.path.join(OUT, 'plain.pdf'))
encrypted(data, '', 'restricted.pdf')       # opens without asking, but the content is encrypted
encrypted(data, 'secret', 'password.pdf')
print('fixtures written to', OUT)
