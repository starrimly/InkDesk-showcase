<h1 align="center">InkDesk // Kindle Paperwhite 6</h1>
<p align="center"><em>Organize a Calibre library and send books to a Kindle over USB.</em></p>
<p align="center">
<img alt="platform Windows" src="https://img.shields.io/badge/platform-Windows-40566b?style=flat-square">
<img alt="stack Qt 6" src="https://img.shields.io/badge/stack-Qt%206-52665e?style=flat-square">
<img alt="license GPLv3" src="https://img.shields.io/badge/license-GPLv3-665c50?style=flat-square">
</p>
<p align="center"><a href="README.md">简体中文</a> &nbsp; / &nbsp; English</p>
<p align="center"><a href="#features">Features</a> &nbsp; · &nbsp; <a href="#demo">Demo</a> &nbsp; · &nbsp; <a href="#build">Build</a> &nbsp; · &nbsp; <a href="#license">License</a></p>

<p align="center">
<a href="assets/view-1.png"><img src="assets/view-1.png" width="92%" alt="InkDesk 1"></a>
</p>

<a id="features"></a>

I usually send a few books to my **Kindle Paperwhite 6 (KPW6)** at a time. I want to pick them from Calibre, fix inconsistent titles and see which ones are already on the reader. InkDesk keeps those steps together in one Windows app and transfers the books over USB.

## Sending a batch

1. **Choose books.** Search the Calibre library by title, author or series. Browse covers in the gallery, then switch to the table to check formats and device status.
2. **Tidy the details.** Open a book’s side panel to edit its title, author, series and volume number. For a series with inconsistent filenames, give the books a shared series name and set their reading order.
3. **Send.** Connect and unlock the Kindle. Once the sidebar shows a connection, select the books and choose **Send selected to KPW6**. The details panel also has a shortcut to convert and send a single book.
4. **Check the queue.** Follow individual conversions and transfers. Retry one failed task or retry all failed tasks together.

Books travel directly to the device over Windows MTP. No cloud upload is required.

## Manga and PDFs

Select manga by volume, then convert it locally or transfer it as soon as conversion finishes. A PDF that already fits the screen can pass through unchanged. For a scan with wide white borders, trim the visible page area to make better use of the display. The operation preserves existing vector text.

## After the transfer

Refresh the device file list, remove finished books, install fonts or export a checklist for organizing Kindle collections. Import clippings to review passages you marked. The statistics view shows the composition of the library and how many books you added over time.

[Book details and transfer](assets/view-2.png)

[Daytime statistics](assets/view-3.png) · [Evening statistics](assets/view-4.png)

InkDesk uses Qt 6 and a local Calibre installation. Some manga conversions require KindleGen. PDF trimming uses Python and PyMuPDF. The Paperwhite 6 is the main target. Other Kindle models still need individual testing.

<a id="demo"></a>

<details>
<summary>Demo · GIF</summary>

![InkDesk · Demo](assets/tour.gif)

*The tour uses 20 fictional books to show selection, editing and statistics. No Kindle was connected during capture.*

</details>

<a id="build"></a>

## Build

[src](src) · [tools](tools) · [tests](tests)

Use VS 2022 x64 Developer PowerShell, CMake, Ninja and Qt 6.6.2 for MSVC. Adjust the Qt path below. On first launch, choose the Calibre directory containing metadata.db.

~~~powershell
$env:Path = "C:\Qt\6.6.2\msvc2019_64\bin;$env:Path"
.\scripts\build.cmd -DCMAKE_PREFIX_PATH=C:/Qt/6.6.2/msvc2019_64
ctest --test-dir build-release --output-on-failure
~~~

<a id="license"></a>

## License

Project source is licensed under [GNU GPL v3.0](LICENSE) (GPL-3.0-only). Provide corresponding source when distributing modified builds, as required by the license. Third-party components retain their own licenses.

[Security](SECURITY.md)
