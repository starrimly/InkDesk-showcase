[简体中文](README.md) · **English**

![InkDesk · Windows   /   Calibre + Kindle](assets/banner.svg)

# InkDesk

Manage a Calibre library, prepare manga and transfer books to a Kindle from one Windows desktop app.

![InkDesk · Interface tour](assets/tour.gif)

> Follow 20 fictional books from browsing to library trends.

**Full-size screenshots**  [Browse 20 sample books](assets/view-1.png) · [Inspect metadata](assets/view-2.png) · [Explore library trends](assets/view-3.png) · [Switch to dusk](assets/view-4.png)

## Features

| Tool | What you can do |
|---|---|
| **Find a title** | Search titles and authors, switch between covers and rows, then filter by text, manga or study material. |
| **Fix metadata** | Inspect format, size and device status in the drawer. Edit titles, authors, series and volume numbers. Back up before batch operations. |
| **Prepare pages** | Organize manga sources, choose conversion quality and keep original PDF margins or trim them for the reader. |
| **Track transfers** | Queue conversions and deliveries, follow progress and inspect Paperwhite 6 files before removing anything. |
| **Review highlights** | Organize passages from Kindle clipping files. Keep your private annotations separate from demo libraries. |
| **Read trends** | Explore collection composition, daily additions, manga sources and queue activity in either display theme. |

## From library to reader

1. **Find a book.** Check covers and titles in the Calibre library. Start with a test library and back up the original before bulk metadata edits.
2. **Prepare it.** Choose the manga source and follow the conversion queue. PDF trimming adjusts the visible page area while preserving vector text.
3. **Transfer it.** Connect and unlock the Kindle over USB. Confirm the target in the device tools and try one book first. The primary target is the Paperwhite 6.

## Try it without a Kindle

Set the Calibre library and program folders, refresh the library and open statistics. Check the total and recent additions, then find one of those books in the library. Transfers require Windows to recognize the MTP device.

## Components and data

The desktop app uses C++20, Qt 6 and SQLite. Some conversions need Calibre command-line tools or KindleGen. PDF trimming requires Python and PyMuPDF. Supply tools you have permission to use. Hide reading history, highlights and library paths in shared images.


### Inside the app

<p align="center">
<a href="assets/view-1.png"><img src="assets/view-1.png" width="48%" alt="Browse 20 sample books"></a>
<a href="assets/view-4.png"><img src="assets/view-4.png" width="48%" alt="Switch to dusk"></a>
</p>

---

This preview contains documentation only. The walkthrough assumes an existing development build. No download is available here.

[Security and privacy](SECURITY.md)
