#include "formats.hpp"
#include <miniz/miniz.h>
#include <random>
#include <stdexcept>

using namespace aurora;
namespace {
void require(bool condition, const string &message) {
    if (!condition)
        throw std::runtime_error(message);
}
struct Sandbox {
    Path root = fs::temp_directory_path() / ("aurora-formats-" + std::to_string(std::random_device{}()));
    Sandbox() { require(fs::create_directory(root), "Temporary folder"); }
    ~Sandbox() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    string convert(const string &name, const string &bytes) {
        auto file = root / fs::u8path(name);
        writeFile(file, bytes);
        return importDocument(file);
    }
    void reject(const string &name, const string &bytes) {
        try {
            convert(name, bytes);
        } catch (const std::exception &) {
            return;
        }
        throw std::runtime_error("Unexpected import " + name);
    }
};
string archive(const std::map<string, string> &parts) {
    mz_zip_archive zip{};
    require(mz_zip_writer_init_heap(&zip, 0, 0), "ZIP writer");
    for (const auto &[name, bytes] : parts)
        require(mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(), 6), name);
    void *data = nullptr;
    size_t size = 0;
    require(mz_zip_writer_finalize_heap_archive(&zip, &data, &size), "ZIP creation");
    mz_zip_writer_end(&zip);
    string bytes(static_cast<char *>(data), size);
    mz_free(data);
    return bytes;
}
void roundTrip(Sandbox &temp) {
    const string title = "Aurora <&> 说明";
    const string source = "# Aurora 说明\n\nAlpha content & Beta\n\n**Bold** and _italic_\n\n🌅\n";
    for (string ext : {"md", "docx", "odt", "epub", "rtf", "tex", "html", "txt"}) {
        auto out = exportDocument(ext, title, source, {}, "zh");
        require(!out.empty(), ext + " export");
        if (ext == "tex") {
            require(out.find("ctexart") != string::npos &&
                        out.find("Alpha content \\& Beta") != string::npos,
                    "LaTeX");
            continue;
        }
        if (ext == "rtf") {
            require(out.find("\\u-10180?\\u-8443?") != string::npos, "RTF surrogate pair");
            continue;
        }
        if (ext == "epub" || ext == "odt")
            require(out.find("mimetypeapplication/") == 30 && out.at(8) == 0 && out.at(18) != 0,
                    ext + " stored MIME entry");
        auto text = temp.convert("test." + ext, out);
        require(text.find("Alpha content & Beta") != string::npos, ext + " round trip");
        require(text.find("Aurora 说明") != string::npos && text.find("🌅") != string::npos,
                ext + " Unicode");
        if (ext != "txt")
            require(text.find("# Aurora 说明") == 0, ext + " headings");
        if (ext == "md")
            require(text == source, "Original Markdown");
    }
}
void images(Sandbox &temp) {
    const string source = "![p](./images/one%20two.png)\n\n![remote](https://example.com/p.png)\n\n"
                          "![outside](../secret.png)\n\n[bad](javascript:evil)\n\n<script>text</script>";
    Library library(temp.root / "library", {});
    fs::create_directory(temp.root / "images");
    const string pixels("\0raw\xff", 5);
    writeFile(temp.root / "images/one two.png", pixels);
    auto note = temp.root / fs::u8path("笔记.md");
    writeFile(note, source);
    auto doc = library.open(note).at("docs").at(0);
    auto pics = collectImages(library, doc.at("nativeId"), source);
    require(pics.size() == 1 && pics.at("images/one two.png") == pixels, "Only local pictures");
    auto page = exportDocument("html", "note", source, pics);
    require(page.find("data:image/png;base64," + base64(pixels)) != string::npos, "Embed image");
    for (const auto *forbidden : {"<script>", "javascript:", "example.com", "secret.png"})
        require(page.find(forbidden) == string::npos, string("Unsafe export ") + forbidden);
    pics["../other.png"] = "bad";
    pics["/outside.gif"] = "bad";
    pics["C:\\drive.png"] = "bad";
    const auto bytes = bundleDocument("folder/笔记.md", source, pics);
    mz_zip_archive zip{};
    require(mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0), "Open bundle");
    require(mz_zip_reader_get_num_files(&zip) == 2, "No traversal");
    require(mz_zip_reader_locate_file(&zip, "笔记.md", nullptr, 0) >= 0, "Note in ZIP");
    string data(pixels.size(), ' ');
    require(mz_zip_reader_extract_file_to_mem(&zip, "images/one two.png", data.data(), data.size(), 0) &&
                data == pixels,
            "Image in ZIP");
    mz_zip_reader_end(&zip);
}
void imports(Sandbox &temp) {
    auto html =
        temp.convert("test.HTML", "<head><title>skip</title></head><h1>Hi &#x1F305;</h1><p>One &amp; "
                                  "two<br>three<script>alert(1)</script><style>hidden</style>");
    require(html == "# Hi 🌅\n\nOne & two\nthree", "Local HTML");
    auto csv = temp.convert("test.csv", "A,B\r\n\"a,b\",\"c|d\"\r\n\"quote\"\"\",\"two\nlines\"\n");
    require(csv == "| A | B |\n| --- | --- |\n| a,b | c\\|d |\n| quote\" | two lines |", "Quoted CSV");
    require(temp.convert("test.tsv", "A\tB\nOne\tTwo").find("One | Two") != string::npos, "TSV");
    require(temp.convert("test.json", "{\"b\":2,\"a\":1}") ==
                "~~~json\n{\n  \"b\": 2,\n  \"a\": 1\n}\n~~~",
            "JSON");
    require(temp.convert("test.xml", "<p>~~~</p>") == "~~~~xml\n<p>~~~</p>\n~~~~", "XML fence");
    auto pptx =
        archive({{"ppt/slides/slide10.xml", "<p><t>Ten</t></p>"},
                 {"ppt/slides/slide2.xml",
                  "<slide xmlns:a='a'><a:p><a:t>Two</a:t></a:p><a:p><a:t>Text</a:t></a:p></slide>"}});
    require(temp.convert("test.pptx", pptx) == "## Two\n\nText\n\n## Ten", "Presentation order");
    auto xlsx = archive(
        {{"xl/workbook.xml", "<sheet name='Costs'/>"},
         {"xl/sharedStrings.xml", "<si><t>Food</t></si>"},
         {"xl/worksheets/sheet1.xml",
          "<worksheet><row><c t='s' r='A1'><v>0</v></c><c r='C1'><v>42</v></c></row></worksheet>"}});
    require(temp.convert("test.xlsx", xlsx) == "## Costs\n\n| Food |  | 42 |\n| --- | --- | --- |",
            "Sparse worksheet");
    auto ods = archive(
        {{"content.xml",
          "<table table:name='Expenses'><table-row><table-cell><p>Price</p></table-cell><table-cell "
          "table:number-columns-repeated='999999'/></table-row></table>"}});
    require(temp.convert("test.ods", ods) == "## Expenses\n\n| Price |\n| --- |",
            "Trailing empty ODS cells");
    require(temp.convert(
                "test.odp",
                archive({{"content.xml",
                          "<draw:page><text:h>Intro</text:h><text:p>First</text:p></draw:page>"}})) ==
                "# Intro\n\nFirst",
            "OpenDocument slides");
    auto epub =
        archive({{"META-INF/container.xml",
                  "<container><rootfiles><rootfile full-path='OPS/book.opf'/></rootfiles></container>"},
                 {"OPS/book.opf", "<package><manifest><item id='a' href='../a.xhtml'/><item id='b' "
                                  "href='b%201.xhtml'/></manifest><spine><itemref idref='b'/><itemref "
                                  "idref='a'/></spine></package>"},
                 {"OPS/b 1.xhtml", "<p>First</p>"},
                 {"a.xhtml", "<p>Second</p>"},
                 {"nav.xhtml", "<p>Skip</p>"}});
    require(temp.convert("test.epub", epub) == "First\n\nSecond", "EPUB spine order");
    temp.reject("invalid.json", "{");
    temp.reject("invalid.docx", "bad zip");
    temp.reject("invalid.odt", archive({{"content.xml", "<!DOCTYPE x><text:p>ignore</text:p>"}}));
    temp.reject("column.xlsx", archive({{"xl/worksheets/sheet1.xml", "<row><c r='XFE1'/></row>"}}));
    temp.reject(
        "expand.ods",
        archive(
            {{"content.xml",
              "<table><table-row "
              "table:number-rows-repeated='9999999'><table-cell>a</table-cell></table-row></table>"}}));
    temp.reject("oversize.docx", archive({{"word/document.xml", string((16u << 20) + 1, 'a')}}));
}
} // namespace
int main() {
    Sandbox temp;
    roundTrip(temp);
    imports(temp);
    images(temp);
}
