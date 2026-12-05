# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2023 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_library(frontend_common STATIC
    config.cpp
    config.h
    content_manager.h
    firmware_manager.h
    firmware_manager.cpp
    data_manager.h data_manager.cpp
    play_time_manager.cpp
    play_time_manager.h
    settings_generator.h settings_generator.cpp
    mod_manager.h mod_manager.cpp
    metadata_scraper/https_transport.cpp metadata_scraper/https_transport.h
    metadata_scraper/image.cpp metadata_scraper/image.h
    metadata_scraper/metadata_writer.cpp metadata_scraper/metadata_writer.h
    metadata_scraper/scraper.cpp metadata_scraper/scraper.h
    metadata_scraper/screenscraper.cpp metadata_scraper/services.h
    metadata_scraper/text.cpp metadata_scraper/text.h
    metadata_scraper/thegamesdb.cpp metadata_scraper/transport.h)

# The metadata scraper (8.24) speaks HTTPS through the httplib and OpenSSL that common already
# links in every build (common/httplib.h turns TLS on), so it is not tied to ENABLE_WEB_SERVICE.
target_link_libraries(frontend_common PRIVATE httplib::httplib nlohmann_json::nlohmann_json
    OpenSSL::SSL OpenSSL::Crypto)

if (ENABLE_UPDATE_CHECKER)
    target_link_libraries(frontend_common PRIVATE httplib::httplib)
    target_link_libraries(frontend_common PRIVATE nlohmann_json::nlohmann_json)
    target_sources(frontend_common PRIVATE
        update_checker.cpp
        update_checker.h)
    target_link_libraries(frontend_common PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()

create_target_directory_groups(frontend_common)
target_link_libraries(frontend_common
    PUBLIC core SimpleIni::SimpleIni frozen::frozen-headers
    PRIVATE common Boost::headers)
