#include "category.h"

#include <algorithm>
#include <array>

#include "text.h"

namespace dilim {
namespace {
struct Entry {
    std::string_view ext;
    Category cat;
};
constexpr bool operator<(const Entry& a, const Entry& b) { return a.ext < b.ext; }

constexpr auto makeTable() {
    using enum Category;
    std::array table = std::to_array<Entry>({
        // programs and game data
        {"exe", Apps}, {"dll", Apps}, {"msi", Apps}, {"sys", Apps}, {"msix", Apps}, {"appx", Apps}, {"msu", Apps},
        {"cab", Apps}, {"pak", Apps}, {"ucas", Apps}, {"utoc", Apps}, {"vpk", Apps}, {"bundle", Apps}, {"assets", Apps},
        {"ress", Apps}, {"forge", Apps}, {"rpf", Apps}, {"ba2", Apps}, {"bsa", Apps}, {"wad", Apps}, {"big", Apps},
        {"cas", Apps}, {"psarc", Apps}, {"apk", Apps}, {"ocx", Apps}, {"mui", Apps},
        {"rpkg", Apps}, {"scs", Apps}, {"nxa", Apps}, {"grp", Apps}, {"blp", Apps}, {"bank", Apps},
        // video
        {"mp4", Video}, {"mkv", Video}, {"avi", Video}, {"mov", Video}, {"wmv", Video}, {"webm", Video}, {"flv", Video},
        {"m4v", Video}, {"mpg", Video}, {"mpeg", Video}, {"m2ts", Video}, {"vob", Video}, {"3gp", Video},
        // images
        {"jpg", Images}, {"jpeg", Images}, {"png", Images}, {"gif", Images}, {"bmp", Images}, {"webp", Images},
        {"heic", Images}, {"tif", Images}, {"tiff", Images}, {"psd", Images}, {"psb", Images}, {"raw", Images},
        {"cr2", Images}, {"cr3", Images}, {"nef", Images}, {"arw", Images}, {"dng", Images}, {"svg", Images},
        {"ico", Images}, {"avif", Images}, {"dds", Images}, {"tga", Images}, {"exr", Images},
        // archives
        {"zip", Archives}, {"rar", Archives}, {"7z", Archives}, {"gz", Archives}, {"tar", Archives}, {"xz", Archives},
        {"bz2", Archives}, {"zst", Archives}, {"tgz", Archives}, {"lz4", Archives},
        // audio
        {"mp3", Audio}, {"wav", Audio}, {"flac", Audio}, {"m4a", Audio}, {"aac", Audio}, {"ogg", Audio}, {"opus", Audio},
        {"wma", Audio}, {"aiff", Audio}, {"mid", Audio}, {"wem", Audio}, {"bnk", Audio},
        // documents
        {"pdf", Documents}, {"doc", Documents}, {"docx", Documents}, {"xls", Documents}, {"xlsx", Documents},
        {"ppt", Documents}, {"pptx", Documents}, {"txt", Documents}, {"rtf", Documents}, {"odt", Documents},
        {"ods", Documents}, {"epub", Documents}, {"csv", Documents}, {"one", Documents}, {"md", Documents},
        {"pst", Documents}, {"ost", Documents},
        // code, build output, data
        {"c", Code}, {"h", Code}, {"cpp", Code}, {"hpp", Code}, {"cc", Code}, {"cs", Code}, {"js", Code}, {"mjs", Code},
        {"ts", Code}, {"tsx", Code}, {"jsx", Code}, {"py", Code}, {"pyc", Code}, {"pyd", Code}, {"java", Code},
        {"jar", Code}, {"class", Code}, {"go", Code}, {"rs", Code}, {"rlib", Code}, {"rmeta", Code}, {"lua", Code},
        {"luau", Code}, {"json", Code}, {"xml", Code}, {"yml", Code}, {"yaml", Code}, {"html", Code}, {"css", Code},
        {"map", Code}, {"obj", Code}, {"o", Code}, {"lib", Code}, {"a", Code}, {"pdb", Code}, {"ipch", Code},
        {"pch", Code}, {"nupkg", Code}, {"sql", Code}, {"db", Code}, {"sqlite", Code}, {"pack", Code}, {"idx", Code},
        {"php", Code}, {"sh", Code}, {"ps1", Code}, {"vue", Code}, {"wasm", Code}, {"gguf", Code}, {"safetensors", Code}, {"onnx", Code},
        // disk images, virtual machines
        {"iso", DiskImages}, {"img", DiskImages}, {"vhd", DiskImages}, {"vhdx", DiskImages}, {"vdi", DiskImages},
        {"vmdk", DiskImages}, {"qcow2", DiskImages}, {"wim", DiskImages}, {"esd", DiskImages}, {"dmg", DiskImages},
        {"vmem", DiskImages},
    });
    std::sort(table.begin(), table.end());
    return table;
}
constexpr auto kTable = makeTable();
}  // namespace

std::wstring_view extensionOf(std::wstring_view name) {
    const size_t dot = name.rfind(L'.');
    if (dot == std::wstring_view::npos || dot == 0 || dot + 1 == name.size()) return {};
    return name.substr(dot + 1);
}

Category categoryOf(std::wstring_view name) {
    const auto ext = extensionOf(name);
    char buf[12];
    if (ext.empty() || ext.size() > sizeof buf) return Category::Other;
    for (size_t i = 0; i < ext.size(); ++i) {
        if (ext[i] >= 0x80) return Category::Other;
        buf[i] = static_cast<char>(foldChar(ext[i]));
    }
    const std::string_view key(buf, ext.size());
    const auto it = std::lower_bound(kTable.begin(), kTable.end(), key, [](const Entry& e, std::string_view k) { return e.ext < k; });
    return it != kTable.end() && it->ext == key ? it->cat : Category::Other;
}

}  // namespace dilim
