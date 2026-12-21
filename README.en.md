[简体中文](README.md) · **English**

![InkDesk 墨纸书台 · Kindle Paperwhite 6   /   Calibre   /   Windows](assets/banner.svg)

# InkDesk 墨纸书台

I usually send a few books to my **Kindle Paperwhite 6 (KPW6)** at a time. I want to pick them from Calibre, fix inconsistent titles and see which ones are already on the reader. InkDesk keeps those steps together in one Windows app and transfers the books over USB.

## Sending a batch

1. **Choose books.** Search the Calibre library by title, author or series. Browse covers in the gallery, then switch to the table to check formats and device status.
2. **Tidy the details.** Open a book’s side panel to edit its title, author, series and volume number. For a series with inconsistent filenames, give the books a shared series name and set their reading order.
3. **Send.** Connect and unlock the Kindle. Once the sidebar shows a connection, select the books and choose **Send selected to KPW6**. The details panel also has a shortcut to convert and send a single book.
4. **Check the queue.** Follow individual conversions and transfers. Retry one failed task or retry all failed tasks together.

Books travel directly to the device over Windows MTP. No cloud upload is required.

![InkDesk 墨纸书台 · Interface tour](assets/tour.gif)

*The tour uses 20 fictional books to show selection, editing and statistics. No Kindle was connected during capture.*

## Manga and PDFs

Select manga by volume, then convert it locally or transfer it as soon as conversion finishes. A PDF that already fits the screen can pass through unchanged. For a scan with wide white borders, trim the visible page area to make better use of the display. The operation preserves existing vector text.

## After the transfer

Refresh the device file list, remove finished books, install fonts or export a checklist for organizing Kindle collections. Import clippings to review passages you marked. The statistics view shows the composition of the library and how many books you added over time.

<p align="center">
<a href="assets/view-1.png"><img src="assets/view-1.png" width="48%" alt="Cover gallery"></a>
<a href="assets/view-2.png"><img src="assets/view-2.png" width="48%" alt="Book details and transfer action"></a>
</p>

[Daytime statistics](assets/view-3.png) · [Evening statistics](assets/view-4.png)

InkDesk uses Qt 6 and a local Calibre installation. Some manga conversions require KindleGen. PDF trimming uses Python and PyMuPDF. The Paperwhite 6 is the main target. Other Kindle models still need individual testing.

---

This repository showcases the app. Source code and installers are not included. [Security and privacy](SECURITY.md)
