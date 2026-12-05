// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include "frontend_common/metadata_scraper/transport.h"

namespace MetadataScraper {

// The app's transport: the build's httplib with OpenSSL (common/httplib.h), HTTPS only.
[[nodiscard]] std::unique_ptr<Transport> MakeHttpsTransport();
// The steady clock and a real sleep.
[[nodiscard]] std::unique_ptr<Clock> MakeSystemClock();

} // namespace MetadataScraper
