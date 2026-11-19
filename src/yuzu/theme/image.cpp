// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/image.h"

#include <QFileInfo>
#include <QImageReader>
#include <QString>

namespace DesktopTheme {

QImage ReadPackageImage(const std::filesystem::path& canonical_file, std::string& error) {
    const QFileInfo info(QString::fromStdString(canonical_file.string()));
    const QString suffix = info.suffix().toLower();
    QByteArray format;
    if (suffix == QStringLiteral("png")) {
        format = "png";
    } else if (suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg")) {
        format = "jpeg";
    } else if (suffix == QStringLiteral("svg")) {
        format = "svg";
    } else {
        error = "Unsupported image extension";
        return {};
    }
    QImageReader reader(info.filePath(), format);
    reader.setDecideFormatFromContent(false);
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 4096 || size.height() > 4096) {
        error = "Image cannot be decoded as " + format.toStdString() + " or exceeds 4096 pixels";
        return {};
    }
    QImage image = reader.read();
    if (image.isNull()) {
        error = reader.errorString().toStdString();
    }
    return image;
}

} // namespace DesktopTheme
