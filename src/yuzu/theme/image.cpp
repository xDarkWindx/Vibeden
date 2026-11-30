// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/image.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QString>

namespace DesktopTheme {

QImage ReadPackageImage(const std::filesystem::path& canonical_file, std::string& error) {
    const QFileInfo info(QStringFromPath(canonical_file));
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

bool ReadResourceHead(const std::filesystem::path& resource, std::string& head, std::string& error) {
    QFile file(QStringFromPath(resource));
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString().toStdString();
        return false;
    }
    head = file.read(4).toStdString();
    return true;
}

} // namespace DesktopTheme
