# -*- coding: utf-8 -*-
"""Lossless PDF white-margin CropBox trimmer for Kindle Paperwhite 6 (1264x1680).

Detects non-white ink bounding box per page using PyMuPDF (fitz) and updates
only the PDF page CropBox, preserving vector text, bookmarks/TOC, and file size.
"""
import sys
import os
import tempfile


def crop_pdf(src: str, dst: str, pad_ratio: float = 0.018) -> int:
    import fitz

    doc = None
    tmp_path = None
    try:
        doc = fitz.open(src)
        if doc.is_encrypted:
            return 2

        cropped_pages = 0
        for page in doc:
            rect = page.rect
            if rect.width <= 10 or rect.height <= 10:
                continue

            # Render low-DPI grayscale pixmap just to locate ink bounds fast
            zoom = 72.0 / 72.0
            pix = page.get_pixmap(matrix=fitz.Matrix(zoom, zoom), colorspace=fitz.csGRAY, alpha=False)
            w, h = pix.width, pix.height
            if w < 16 or h < 16:
                continue
            samples = pix.samples
            # Pixmap rows are `stride` bytes apart, which may exceed `w` due to padding.
            stride = pix.stride

            # Compute row/col ink counts (ignore isolated speckles)
            row_th = max(2, int(w * 0.004))
            col_th = max(2, int(h * 0.004))

            y0, y1 = h, -1
            for y in range(h):
                off = y * stride
                row = samples[off:off + w]
                dark = sum(1 for v in row if v < 235)
                if dark > row_th:
                    if y0 == h:
                        y0 = y
                    y1 = y

            if y1 <= y0:
                continue

            x0, x1 = w, -1
            for x in range(w):
                dark = 0
                for y in range(y0, y1 + 1):
                    if samples[y * stride + x] < 235:
                        dark += 1
                        if dark > col_th:
                            break
                if dark > col_th:
                    if x0 == w:
                        x0 = x
                    x1 = x

            if x1 <= x0:
                continue

            # Convert back to page coordinates and apply comfortable reading padding
            sx = rect.width / float(w)
            sy = rect.height / float(h)
            pad_x = rect.width * pad_ratio
            pad_y = rect.height * pad_ratio

            nx0 = max(rect.x0, rect.x0 + x0 * sx - pad_x)
            ny0 = max(rect.y0, rect.y0 + y0 * sy - pad_y)
            nx1 = min(rect.x1, rect.x0 + (x1 + 1) * sx + pad_x)
            ny1 = min(rect.y1, rect.y0 + (y1 + 1) * sy + pad_y)

            # Safety guard: only crop when resulting box is reasonable (>= 15% width/height)
            if (nx1 - nx0) >= rect.width * 0.15 and (ny1 - ny0) >= rect.height * 0.15:
                new_rect = fitz.Rect(nx0, ny0, nx1, ny1)
                if new_rect.width < rect.width * 0.98 or new_rect.height < rect.height * 0.98:
                    page.set_cropbox(new_rect)
                    cropped_pages += 1

        # Nothing was cropped: keep the original file untouched and let the caller
        # fall back to a plain copy instead of emitting a degenerate output.
        if cropped_pages == 0:
            print("OK cropped=0")
            return 4

        os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
        fd, tmp_path = tempfile.mkstemp(prefix="inkdesk_crop_", suffix=".pdf",
                                        dir=os.path.dirname(os.path.abspath(dst)))
        os.close(fd)
        doc.save(tmp_path, garbage=3, deflate=True)
        doc.close()
        doc = None
        os.replace(tmp_path, dst)
        tmp_path = None
        print(f"OK cropped={cropped_pages}")
        return 0
    finally:
        if doc is not None:
            try:
                doc.close()
            except Exception:
                pass
        if tmp_path is not None and os.path.exists(tmp_path):
            try:
                os.remove(tmp_path)
            except Exception:
                pass


def main() -> int:
    if len(sys.argv) < 3:
        print("Usage: pdf_crop.py <src.pdf> <dst.pdf>", file=sys.stderr)
        return 1
    src, dst = sys.argv[1], sys.argv[2]
    try:
        return crop_pdf(src, dst)
    except Exception as exc:
        print(f"ERR: {exc}", file=sys.stderr)
        return 3


if __name__ == "__main__":
    sys.exit(main())
