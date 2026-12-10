// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/package.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "yuzu/theme/path_util.h"
#include "yuzu/theme/sheet.h"

namespace DesktopTheme {
namespace {

constexpr std::uintmax_t MaxManifestBytes = 1024 * 1024;
constexpr std::uintmax_t MaxImageBytes = 16 * 1024 * 1024;
constexpr std::uintmax_t MaxFontBytes = 32 * 1024 * 1024;
constexpr std::uint32_t MaxImageDimension = 4096;

std::string LowerAscii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool IsSafeRelativePath(std::string_view raw) {
    if (raw.empty() || raw.front() == '/' || raw.find('\\') != std::string_view::npos ||
        raw.find(':') != std::string_view::npos) {
        return false;
    }
    const auto rel = PathFromUtf8(raw);
    if (rel.is_absolute() || rel.has_root_path()) {
        return false;
    }
    bool has_component = false;
    for (const auto& part : rel) {
        const auto s = Utf8FromPath(part);
        if (s.empty() || s == "." || s == "..") {
            return false;
        }
        has_component = true;
    }
    return has_component;
}

bool IsContainedIn(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    auto root_it = root.begin();
    auto cand_it = candidate.begin();
    for (; root_it != root.end(); ++root_it, ++cand_it) {
        if (cand_it == candidate.end() || *root_it != *cand_it) {
            return false;
        }
    }
    return cand_it != candidate.end();
}

std::optional<std::filesystem::path> ResolveContainedFile(const std::filesystem::path& canonical_root,
                                                          const std::filesystem::path& raw_path,
                                                          std::uintmax_t max_bytes) {
    std::error_code ec;
    const auto canonical_file = std::filesystem::canonical(raw_path, ec);
    if (ec || !IsContainedIn(canonical_root, canonical_file)) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(canonical_file, ec) || ec) {
        return std::nullopt;
    }
    const auto size = std::filesystem::file_size(canonical_file, ec);
    if (ec || size == 0 || size > max_bytes) {
        return std::nullopt;
    }
    return canonical_file;
}

std::uint16_t ReadBE16(const unsigned char* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

std::uint32_t ReadBE32(const unsigned char* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

bool CheckPngDimensions(std::ifstream& file) {
    unsigned char header[24]{};
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (file.gcount() != sizeof(header)) {
        return false;
    }
    static constexpr unsigned char sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (!std::equal(std::begin(sig), std::end(sig), header)) {
        return false;
    }
    if (ReadBE32(header + 8) < 13 || header[12] != 'I' || header[13] != 'H' ||
        header[14] != 'D' || header[15] != 'R') {
        return false;
    }
    const auto width = ReadBE32(header + 16);
    const auto height = ReadBE32(header + 20);
    return width >= 1 && width <= MaxImageDimension && height >= 1 && height <= MaxImageDimension;
}

bool CheckJpegDimensions(std::ifstream& file) {
    unsigned char soi[2]{};
    file.read(reinterpret_cast<char*>(soi), 2);
    if (file.gcount() != 2 || soi[0] != 0xFF || soi[1] != 0xD8) {
        return false;
    }
    while (file) {
        int b = file.get();
        if (b == EOF) {
            return false;
        }
        if (b != 0xFF) {
            continue;
        }
        int marker = file.get();
        while (marker == 0xFF) {
            marker = file.get();
        }
        if (marker == EOF || marker == 0xD9 || marker == 0xDA) {
            return false;
        }
        if (marker == 0x00 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) {
            continue;
        }
        unsigned char len_bytes[2]{};
        file.read(reinterpret_cast<char*>(len_bytes), 2);
        if (file.gcount() != 2) {
            return false;
        }
        const auto segment_len = ReadBE16(len_bytes);
        if (segment_len < 2) {
            return false;
        }
        const bool is_sof = (marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 &&
                            marker != 0xC8 && marker != 0xCC;
        if (is_sof) {
            if (segment_len < 7) {
                return false;
            }
            unsigned char sof[5]{};
            file.read(reinterpret_cast<char*>(sof), sizeof(sof));
            if (file.gcount() != sizeof(sof)) {
                return false;
            }
            const auto height = ReadBE16(sof + 1);
            const auto width = ReadBE16(sof + 3);
            return width >= 1 && width <= MaxImageDimension && height >= 1 &&
                   height <= MaxImageDimension;
        }
        file.seekg(segment_len - 2, std::ios::cur);
    }
    return false;
}

// Cheap shape check only: the first 4 KiB must open with an optional BOM, XML declarations, comments or a
// simple DOCTYPE, then "<svg". Full SVG validation (and any external reference it makes) is left to the renderer.
bool LooksLikeSvg(const std::filesystem::path& file_path) {
    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::string head(4096, '\0');
    file.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(file.gcount()));
    std::string_view rest(head);
    if (rest.starts_with("\xEF\xBB\xBF")) {
        rest.remove_prefix(3);
    }
    const auto skip_space = [&rest] {
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front()))) {
            rest.remove_prefix(1);
        }
    };
    for (;;) {
        skip_space();
        if (rest.starts_with("<!DOCTYPE")) {
            // A plain DOCTYPE is common in editor exports; an internal subset ('[') can declare entities.
            const auto end = rest.find('>');
            if (end == std::string_view::npos || rest.substr(0, end).find('[') != std::string_view::npos) {
                return false;
            }
            rest.remove_prefix(end + 1);
            continue;
        }
        const bool xml = rest.starts_with("<?xml");
        if (!xml && !rest.starts_with("<!--")) {
            break;
        }
        const auto end = rest.find(xml ? "?>" : "-->");
        if (end == std::string_view::npos) {
            return false;
        }
        rest.remove_prefix(end + (xml ? 2 : 3));
    }
    if (!rest.starts_with("<svg")) {
        return false;
    }
    rest.remove_prefix(4);
    return !rest.empty() && (std::isspace(static_cast<unsigned char>(rest.front())) ||
                             rest.front() == '>' || rest.front() == '/');
}

// A font extension and the signature in the first four bytes.
bool IsFontSignature(const std::filesystem::path& file_path, std::string_view head) {
    const auto ext = LowerAscii(Utf8FromPath(file_path.extension()));
    if (ext != ".ttf" && ext != ".otf" && ext != ".ttc" && ext != ".woff" && ext != ".woff2") {
        return false;
    }
    if (head.size() < 4) {
        return false;
    }
    head = head.substr(0, 4);
    return head == std::string_view("\x00\x01\x00\x00", 4) || head == "true" || head == "OTTO" ||
           head == "ttcf" || head == "wOFF" || head == "wOF2";
}

bool ValidateFontFile(const std::filesystem::path& file_path) {
    std::ifstream file(file_path, std::ios::binary);
    char tag[4]{};
    file.read(tag, sizeof(tag));
    if (file.gcount() != sizeof(tag)) {
        return false;
    }
    return IsFontSignature(file_path, std::string_view(tag, sizeof(tag)));
}

bool ValidateImageFile(const std::filesystem::path& file_path,
                       ImageDecodeValidator image_validator, bool allow_svg = false) {
    const auto ext = LowerAscii(Utf8FromPath(file_path.extension()));
    if (ext == ".svg" && allow_svg) {
        return LooksLikeSvg(file_path);
    }
    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    bool header_ok = false;
    if (ext == ".png") {
        header_ok = CheckPngDimensions(file);
    } else if (ext == ".jpg" || ext == ".jpeg") {
        header_ok = CheckJpegDimensions(file);
    }
    if (!header_ok) {
        return false;
    }
    if (image_validator != nullptr) {
        std::string decode_error;
        return image_validator(file_path, decode_error);
    }
    return true;
}

bool LooksLikeFontPath(std::string_view font) {
    if (font.find('/') != std::string_view::npos || font.find('\\') != std::string_view::npos ||
        font.find(':') != std::string_view::npos || font.find("..") != std::string_view::npos) {
        return true;
    }
    const auto ext = LowerAscii(Utf8FromPath(PathFromUtf8(font).extension()));
    return ext == ".ttf" || ext == ".otf" || ext == ".ttc" || ext == ".woff" || ext == ".woff2";
}

std::string InvalidImageMessage(const std::filesystem::path& file, const char* what,
                                bool allow_svg = false) {
    if (LowerAscii(Utf8FromPath(file.extension())) == ".svg") {
        if (!allow_svg) {
            return std::string(what) + " must be PNG or JPEG (SVG is only supported for icons)";
        }
        return std::string(what) + " is not a plain svg document (expected <svg after an optional xml "
                                   "declaration, comments or a DOCTYPE without an internal subset)";
    }
    return std::string(what) + " is invalid or exceeds 4096 pixels per axis";
}

// A `font` text: a family name, or a font file of the package registered under `key`.
std::optional<PackageProblem> ValidateFont(const std::string& font, const std::string& json_path,
                                           const std::string& key,
                                           const std::filesystem::path& canonical_root,
                                           const std::string& package_label, ResourceMap& resources) {
    std::error_code ec;
    const bool is_local_candidate = LooksLikeFontPath(font);
    if (!is_local_candidate && std::filesystem::exists(canonical_root / PathFromUtf8(font), ec)) {
        return PackageProblem{package_label, canonical_root / PathFromUtf8(font), json_path,
                              "Font family name matches a file in the package folder; rename the "
                              "file or give the font file path with its ttf, otf, ttc or woff extension"};
    }
    if (!is_local_candidate) {
        return std::nullopt;
    }
    if (!IsSafeRelativePath(font)) {
        return PackageProblem{package_label, canonical_root / PathFromUtf8(font), json_path,
                              "Font path must stay inside the package directory"};
    }
    const auto resolved =
        ResolveContainedFile(canonical_root, canonical_root / PathFromUtf8(font), MaxFontBytes);
    if (!resolved) {
        return PackageProblem{package_label, canonical_root / PathFromUtf8(font), json_path,
                              "Font file is missing or outside the package directory"};
    }
    if (!ValidateFontFile(*resolved)) {
        return PackageProblem{package_label, *resolved, json_path,
                              "Font needs a ttf, otf, ttc, woff or woff2 extension and signature"};
    }
    resources.emplace(key, *resolved);
    return std::nullopt;
}

// `style.sheet`: a .qss file of the package whose url(...) images are package files (PNG, JPEG or
// plain SVG) and whose @name@ tokens are named in the same style's sheetTokens. The sheet is keyed
// by its JSON path; each image by "package:<path>", the key the applier rewrites the url with.
using TokenNames = std::set<std::string, std::less<>>;

std::optional<PackageProblem> ValidateSheet(const Style& style, const TokenNames& tokens,
                                            const std::string& json_path,
                                            const std::filesystem::path& canonical_root,
                                            const std::string& package_label, ResourceMap& resources,
                                            ImageDecodeValidator image_validator) {
    const auto file = canonical_root / PathFromUtf8(style.sheet);
    if (!IsSafeRelativePath(style.sheet)) {
        return PackageProblem{package_label, file, json_path,
                              "Sheet path must stay inside the package directory"};
    }
    const auto resolved = ResolveContainedFile(canonical_root, file, MaxSheetBytes);
    if (!resolved) {
        return PackageProblem{package_label, file, json_path,
                              "Sheet is missing, empty, larger than 1 MiB or outside the package directory"};
    }
    std::ifstream in(*resolved, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (auto problem = SheetSyntaxProblem(text)) {
        return PackageProblem{package_label, *resolved, json_path, *problem};
    }
    for (const auto& token : FindSheetTokens(text)) {
        if (!tokens.contains(token.name)) {
            return PackageProblem{package_label, *resolved, json_path,
                                  "@" + token.name + "@ is used by the sheet but not named in sheetTokens"};
        }
    }
    for (const auto& url : FindSheetUrls(text)) {
        const auto& rel = url.target;
        const auto image = canonical_root / PathFromUtf8(rel);
        if (!IsSafeRelativePath(rel)) {
            return PackageProblem{package_label, image, json_path,
                                  "url(" + rel + "): sheet images must be relative paths inside the package"};
        }
        const auto key = "package:" + rel;
        if (resources.contains(key)) {
            continue;
        }
        const auto found = ResolveContainedFile(canonical_root, image, MaxImageBytes);
        if (!found) {
            return PackageProblem{package_label, image, json_path,
                                  "url(" + rel + ") is missing or outside the package directory"};
        }
        if (!ValidateImageFile(*found, image_validator, true)) {
            return PackageProblem{package_label, *found, json_path,
                                  InvalidImageMessage(*found, "Sheet image", true)};
        }
        resources.emplace(key, *found);
    }
    resources.emplace(json_path, *resolved);
    return std::nullopt;
}

std::optional<PackageProblem> ValidateStyleResources(const Style& style,
                                                     const std::string& layer_path,
                                                     const std::filesystem::path& canonical_root,
                                                     const std::string& package_label,
                                                     ResourceMap& resources,
                                                     ImageDecodeValidator image_validator,
                                                     const TokenNames& layer_tokens) {
    for (const auto& [icon_id, rel] : style.icons) {
        const auto json_path = layer_path + ".style.icons." + icon_id;
        if (!IsSafeRelativePath(rel)) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(rel), json_path,
                                  "Icon path must stay inside the package directory"};
        }
        const auto resolved =
            ResolveContainedFile(canonical_root, canonical_root / PathFromUtf8(rel), MaxImageBytes);
        if (!resolved) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(rel), json_path,
                                  "Icon resource is missing or outside the package directory"};
        }
        if (!ValidateImageFile(*resolved, image_validator, true)) {
            return PackageProblem{package_label, *resolved, json_path,
                                  InvalidImageMessage(*resolved, "Icon image", true)};
        }
        resources.emplace(json_path, *resolved);
    }

    // Package images that are not icons: the background and the frame's nine-slice image.
    const std::pair<const char*, const std::string*> images[] = {
        {"background", style.background ? &style.background->image : nullptr},
        {"frame", style.frame ? &style.frame->image : nullptr},
    };
    for (const auto& [name, rel] : images) {
        if (rel == nullptr) {
            continue;
        }
        const auto json_path = layer_path + ".style." + name + ".image";
        if (!IsSafeRelativePath(*rel)) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(*rel), json_path,
                                  "Image path must stay inside the package directory"};
        }
        const auto resolved =
            ResolveContainedFile(canonical_root, canonical_root / PathFromUtf8(*rel), MaxImageBytes);
        if (!resolved) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(*rel), json_path,
                                  "Image is missing or outside the package directory"};
        }
        if (!ValidateImageFile(*resolved, image_validator)) {
            return PackageProblem{package_label, *resolved, json_path,
                                  InvalidImageMessage(*resolved, "Image")};
        }
        resources.emplace(json_path, *resolved);
    }

    if (!style.sheet.empty()) {
        if (auto problem = ValidateSheet(style, layer_tokens, layer_path + ".style.sheet", canonical_root,
                                         package_label, resources, image_validator)) {
            return problem;
        }
    }

    if (!style.font.empty()) {
        const auto json_path = layer_path + ".style.font";
        return ValidateFont(style.font, json_path, json_path, canonical_root, package_label, resources);
    }

    return std::nullopt;
}

// Image sources of the form "package:<path>" are resolved like icons. The map key is the literal source
// text, which is also what the layout node holds, so a consumer looks the file up by that string.
std::optional<PackageProblem> ValidatePackageSources(const Layer& layer,
                                                     const std::filesystem::path& canonical_root,
                                                     const std::string& package_label,
                                                     ResourceMap& resources,
                                                     ImageDecodeValidator image_validator) {
    for (const auto& [json_path, rel, font] : layer.package_sources) {
        if (font) {
            if (auto problem = ValidateFont(rel, json_path, "font:" + rel, canonical_root, package_label,
                                            resources)) {
                return problem;
            }
            continue;
        }
        const auto key = "package:" + rel;
        if (resources.contains(key)) {
            continue;
        }
        if (!IsSafeRelativePath(rel)) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(rel), json_path,
                                  "Image source must stay inside the package directory"};
        }
        const auto resolved =
            ResolveContainedFile(canonical_root, canonical_root / PathFromUtf8(rel), MaxImageBytes);
        if (!resolved) {
            return PackageProblem{package_label, canonical_root / PathFromUtf8(rel), json_path,
                                  "Image source is missing or outside the package directory"};
        }
        if (!ValidateImageFile(*resolved, image_validator)) {
            return PackageProblem{package_label, *resolved, json_path,
                                  InvalidImageMessage(*resolved, "Image source")};
        }
        resources.emplace(key, *resolved);
    }
    return std::nullopt;
}

// The resources of a built-in package live in the Qt resource system, which std::filesystem cannot
// open: the path is only carried, and the image decoder (which reads ":/" paths) validates it.
std::optional<PackageProblem> ValidateBuiltinImage(const std::string& id, const std::string& rel,
                                                   const std::string& json_path,
                                                   const std::string& key, ResourceMap& resources,
                                                   ImageDecodeValidator image_validator) {
    const auto file = PathFromUtf8(":/themes/" + id + "/" + rel);
    if (!IsSafeRelativePath(rel)) {
        return PackageProblem{id, file, json_path, "Image path must stay inside the package directory"};
    }
    if (image_validator == nullptr) {
        return PackageProblem{id, file, json_path,
                              "Built-in images need an image decoder to be validated"};
    }
    std::string error;
    if (!image_validator(file, error)) {
        return PackageProblem{id, file, json_path,
                              "Built-in image is missing or cannot be decoded: " + error};
    }
    resources.emplace(key, file);
    return std::nullopt;
}

// 8.12 item 5: no built-in package carries font files; a package that needs one is data in
// dist/themes/. A family name is fine; a font file named by a built-in is a build defect, refused.
std::optional<PackageProblem> RefuseBuiltinFontFile(const std::string& id, const std::string& font,
                                                    const std::string& json_path) {
    if (!LooksLikeFontPath(font)) {
        return std::nullopt; // a family name
    }
    return PackageProblem{id, PathFromUtf8(":/themes/" + id + "/" + font), json_path,
                          "Built-in packages carry no font files; ship this package in dist/themes"};
}

std::optional<PackageProblem> ValidateBuiltinStyle(const Style& style, const std::string& id,
                                                   const std::string& layer_path,
                                                   ResourceMap& resources,
                                                   ImageDecodeValidator image_validator) {
    for (const auto& [icon_id, rel] : style.icons) {
        const auto json_path = layer_path + ".style.icons." + icon_id;
        if (auto problem =
                ValidateBuiltinImage(id, rel, json_path, json_path, resources, image_validator)) {
            return problem;
        }
    }
    const std::pair<const char*, const std::string*> images[] = {
        {"background", style.background ? &style.background->image : nullptr},
        {"frame", style.frame ? &style.frame->image : nullptr},
    };
    for (const auto& [name, rel] : images) {
        if (rel == nullptr) {
            continue;
        }
        const auto json_path = layer_path + ".style." + name + ".image";
        if (auto problem =
                ValidateBuiltinImage(id, *rel, json_path, json_path, resources, image_validator)) {
            return problem;
        }
    }
    if (!style.sheet.empty()) {
        return PackageProblem{id, PathFromUtf8(":/themes/" + id + "/" + style.sheet),
                              layer_path + ".style.sheet",
                              "Built-in packages carry no sheet; ship this package in dist/themes"};
    }
    if (!style.font.empty()) {
        return RefuseBuiltinFontFile(id, style.font, layer_path + ".style.font");
    }
    return std::nullopt;
}

} // namespace

std::variant<PackageEntry, PackageProblem> LoadBuiltinPackage(std::string_view bytes,
                                                              std::string_view expected_id,
                                                              ImageDecodeValidator image_validator) {
    const std::string id(expected_id);
    const auto manifest_path = PathFromUtf8(":/themes/" + id + "/theme.json");
    auto parsed = ParseManifest(bytes);
    if (auto* error = std::get_if<Error>(&parsed)) {
        return PackageProblem{id, manifest_path, std::move(error->path), std::move(error->message)};
    }
    auto parsed_manifest = std::move(std::get<ParsedManifest>(parsed));
    if (parsed_manifest.manifest.id != id) {
        return PackageProblem{id, manifest_path, "$.id",
                              "Built-in package ID must be its resource folder name (" + id + ")"};
    }
    ResourceMap resources;
    const auto validate_layer = [&](const Layer& layer,
                                    const std::string& layer_path) -> std::optional<PackageProblem> {
        if (auto problem =
                ValidateBuiltinStyle(layer.style, id, layer_path, resources, image_validator)) {
            return problem;
        }
        for (const auto& group : layer.options) {
            for (const auto& choice : group.choices) {
                if (!choice.style) {
                    continue;
                }
                const auto opt_path = layer_path + ".options." + group.id + ".choices." + choice.id;
                if (auto problem = ValidateBuiltinStyle(*choice.style, id, opt_path, resources,
                                                        image_validator)) {
                    return problem;
                }
            }
        }
        for (const auto& [json_path, rel, font] : layer.package_sources) {
            if (font) {
                if (auto problem = RefuseBuiltinFontFile(id, rel, json_path)) {
                    return problem;
                }
                continue;
            }
            const auto key = "package:" + rel;
            if (resources.contains(key)) {
                continue;
            }
            if (auto problem =
                    ValidateBuiltinImage(id, rel, json_path, key, resources, image_validator)) {
                return problem;
            }
        }
        return std::nullopt;
    };
    auto& manifest = parsed_manifest.manifest;
    if (manifest.ui) {
        if (auto problem = validate_layer(*manifest.ui, "$.ui")) {
            return *problem;
        }
    }
    if (manifest.library) {
        if (auto problem = validate_layer(*manifest.library, "$.library")) {
            return *problem;
        }
    }
    const auto root = PathFromUtf8(":/themes/" + id);
    return PackageEntry{std::move(manifest), root, root, manifest_path, std::move(resources),
                        std::move(parsed_manifest.warnings)};
}

bool IsBuiltinId(std::string_view id) {
    return std::ranges::find(BuiltinIds, id) != BuiltinIds.end();
}

std::variant<PackageEntry, PackageProblem> LoadPackage(const std::filesystem::path& package_dir,
                                                     ImageDecodeValidator image_validator) {
    const std::string fallback_label = Utf8FromPath(package_dir.filename());
    std::error_code ec;
    const auto canonical_root = std::filesystem::canonical(package_dir, ec);
    if (ec || !std::filesystem::is_directory(canonical_root, ec) || ec) {
        return PackageProblem{fallback_label, package_dir, "$",
                              "Package directory is not accessible"};
    }

    const auto manifest_raw = canonical_root / "theme.json";
    if (!std::filesystem::exists(manifest_raw, ec) || ec) {
        return PackageProblem{fallback_label, manifest_raw, "$", "Missing theme.json"};
    }

    const auto canonical_manifest =
        ResolveContainedFile(canonical_root, manifest_raw, MaxManifestBytes);
    if (!canonical_manifest) {
        return PackageProblem{fallback_label, manifest_raw, "$",
                              "Manifest is invalid, exceeds 1 MiB, or escapes package directory"};
    }

    std::ifstream file(*canonical_manifest, std::ios::binary);
    if (!file.is_open()) {
        return PackageProblem{fallback_label, *canonical_manifest, "$",
                              "Failed to open theme.json"};
    }
    const std::string bytes{std::istreambuf_iterator<char>(file),
                            std::istreambuf_iterator<char>()};

    auto parsed = ParseManifest(bytes);
    if (auto* error = std::get_if<Error>(&parsed)) {
        return PackageProblem{fallback_label, *canonical_manifest, std::move(error->path),
                              std::move(error->message)};
    }

    auto parsed_manifest = std::move(std::get<ParsedManifest>(parsed));
    auto manifest = std::move(parsed_manifest.manifest);
    auto warnings = std::move(parsed_manifest.warnings);
    if (IsBuiltinId(manifest.id)) {
        std::string message = "Package ID is reserved for a built-in theme (";
        for (const auto builtin : BuiltinIds) {
            message += std::string(builtin) + ", ";
        }
        message.resize(message.size() - 2);
        message += "); use another id";
        return PackageProblem{manifest.id, *canonical_manifest, "$.id", std::move(message)};
    }

    ResourceMap resources;
    const auto validate_layer = [&](const Layer& layer, const std::string& layer_path)
        -> std::optional<PackageProblem> {
        // A sheet may use any token the layer names, in its style or in an option choice's.
        TokenNames layer_tokens;
        for (const auto& [name, _] : layer.style.sheet_tokens) {
            layer_tokens.insert(name);
        }
        for (const auto& group : layer.options) {
            for (const auto& choice : group.choices) {
                if (choice.style) {
                    for (const auto& [name, _] : choice.style->sheet_tokens) {
                        layer_tokens.insert(name);
                    }
                }
            }
        }
        if (auto problem = ValidateStyleResources(layer.style, layer_path, canonical_root,
                                                  manifest.id, resources, image_validator,
                                                  layer_tokens)) {
            return problem;
        }
        for (const auto& group : layer.options) {
            for (const auto& choice : group.choices) {
                if (choice.style) {
                    const auto opt_path =
                        layer_path + ".options." + group.id + ".choices." + choice.id;
                    if (auto problem = ValidateStyleResources(*choice.style, opt_path, canonical_root,
                                                              manifest.id, resources,
                                                              image_validator, layer_tokens)) {
                        return problem;
                    }
                }
            }
        }
        return ValidatePackageSources(layer, canonical_root, manifest.id, resources,
                                      image_validator);
    };

    if (manifest.ui) {
        if (auto problem = validate_layer(*manifest.ui, "$.ui")) {
            return *problem;
        }
    }
    if (manifest.library) {
        if (auto problem = validate_layer(*manifest.library, "$.library")) {
            return *problem;
        }
    }

    return PackageEntry{std::move(manifest), package_dir, canonical_root, *canonical_manifest,
                        std::move(resources), std::move(warnings)};
}

DiscoveryResult DiscoverPackages(const std::filesystem::path& themes_dir,
                                   ImageDecodeValidator image_validator) {
    DiscoveryResult result;
    std::error_code ec;
    if (!std::filesystem::exists(themes_dir, ec) ||
        !std::filesystem::is_directory(themes_dir, ec) || ec) {
        return result;
    }

    std::vector<std::filesystem::path> children;
    for (const auto& entry : std::filesystem::directory_iterator(themes_dir, ec)) {
        if (entry.is_directory(ec)) {
            children.push_back(entry.path());
        }
    }
    std::ranges::sort(children);

    std::vector<PackageEntry> candidates;
    std::map<std::string, int, std::less<>> counts;
    for (const auto& child : children) {
        auto loaded = LoadPackage(child, image_validator);
        if (auto* problem = std::get_if<PackageProblem>(&loaded)) {
            result.problems.push_back(std::move(*problem));
        } else {
            auto entry = std::move(std::get<PackageEntry>(loaded));
            counts[entry.manifest.id]++;
            candidates.push_back(std::move(entry));
        }
    }

    for (auto& candidate : candidates) {
        if (counts[candidate.manifest.id] > 1) {
            result.problems.push_back(PackageProblem{
                candidate.manifest.id, candidate.manifest_path, "$.id",
                "Duplicate external package ID"});
        } else {
            result.packages.push_back(std::move(candidate));
        }
    }

    return result;
}

} // namespace DesktopTheme
