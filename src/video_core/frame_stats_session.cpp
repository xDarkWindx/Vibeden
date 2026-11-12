// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <fmt/format.h>

#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/scm_rev.h"
#include "common/settings.h"
#include "video_core/back_thread_stats.h"
#include "video_core/frame_stats_session.h"

namespace VideoCommon::FrameStats {

namespace {

/// Numbers `sessao N` in the log and in the file name. The only process-wide state of the feature,
/// and no producer touches it.
std::atomic<u32> g_session_counter{0};

std::filesystem::path PathFromUtf8(const std::string& text) {
    return std::filesystem::path{
        std::u8string{reinterpret_cast<const char8_t*>(text.data()), text.size()}};
}

/// fopen "wbx" (_wfopen with a wide path on Windows): exclusive creation, so an existing file is
/// never truncated. EEXIST is the only open error that makes the writer try another name.
class RealFs {
public:
    OpenResult OpenExclusive(const std::string& path) {
        OpenResult r;
        const std::filesystem::path native = PathFromUtf8(path);
#ifdef _WIN32
        file_ = _wfopen(native.c_str(), L"wbx");
#else
        file_ = std::fopen(native.c_str(), "wbx");
#endif
        // errno is read once, before anything else (the string below may change it).
        const int error = errno;
        if (file_ != nullptr) {
            r.kind = OpenResult::Kind::Opened;
            r.handle = 1;
            return r;
        }
        r.code = error;
        r.text = std::strerror(error);
        r.kind = error == EEXIST ? OpenResult::Kind::Exists : OpenResult::Kind::Error;
        return r;
    }

    std::size_t Write(int, const char* data, std::size_t size) {
        return std::fwrite(data, 1, size, file_);
    }

    bool Close(int, std::string& error) {
        const int rc = std::fclose(file_);
        file_ = nullptr;
        if (rc != 0) {
            error = std::strerror(errno);
            return false;
        }
        return true;
    }

private:
    std::FILE* file_{};
};

/// The local date for the file name. std::localtime shares a static buffer between threads, so the
/// reentrant variants are used; if the conversion fails the name says so instead of carrying a
/// date that looks right.
std::string LocalDate() {
    const std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    const bool converted = t != static_cast<std::time_t>(-1) && localtime_s(&local, &t) == 0;
#else
    const bool converted = t != static_cast<std::time_t>(-1) && localtime_r(&t, &local) != nullptr;
#endif
    char buffer[32];
    if (converted && std::strftime(buffer, sizeof(buffer), "%Y-%m-%d-%H-%M", &local) != 0) {
        return buffer;
    }
    LOG_WARNING(Render_Vulkan,
                "[FrameStats] the local date is unavailable: the file name uses data-desconhecida");
    return "data-desconhecida";
}

/// D2: the refused pipeline builds of the session, by class of message.
std::string FormatRefusalLine(const RefusalSummary& refusals) {
    if (refusals.entries.empty()) {
        return "[FrameStats] recusas de pipeline grafico na sessao: nenhuma";
    }
    std::string text = "[FrameStats] recusas de pipeline grafico na sessao, por classe de mensagem (recusas / "
                       "combinacoes distintas de programas):";
    for (const auto& entry : refusals.entries) {
        text += fmt::format(" [{}] {} / {};", entry.message_class, entry.count, entry.combinations.size());
    }
    return text;
}

} // namespace

u64 SteadyClock::operator()() const {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

Recorder::Recorder() = default;

Recorder::~Recorder() {
    // With the key off nothing ran here: no mutex, no counters.
    if (!BackStats::Enabled()) {
        return;
    }
    // Calls that reached this object outside the session: before Begin, or after End (the summary
    // line was already written by then). Nothing is dropped without a line.
    const HubCounters c = hub_.Counters();
    if (c.Any()) {
        LOG_WARNING(Render_Vulkan, "{}", FormatOutsideSessionLine(number_, c));
    }
}

void Recorder::Begin() {
    const u32 number = ++g_session_counter;
    // The window is read from the Debug option here, once: a change with the game running applies to the next session.
    const u32 seconds = Settings::values.frame_stats_window_s.GetValue();
    const WindowChoice window = ChooseWindow(seconds);
    if (!window.in_range) {
        LOG_ERROR(Render_Vulkan, "[FrameStats] window of {} s is outside {} to {} s: using the default of {} s", seconds,
                  kMinWindowSeconds, kMaxWindowSeconds, kDefaultWindowSeconds);
    }
    SessionConfig config;
    config.number = number;
    config.window_us = window.window_us;
    const BeginStatus status = hub_.Begin(config);
    if (status != BeginStatus::Ok) {
        LOG_ERROR(Render_Vulkan,
                  "[FrameStats] Begin refused ({}): the existing session is left as it is",
                  status == BeginStatus::AlreadyActive ? "already active" : "already closed");
        return;
    }
    number_ = number;
    LOG_INFO(Render_Vulkan,
             "[FrameStats] ligado: sessao {}, cadencia de conclusao do Composite na CPU (nao e "
             "tempo de GPU, nem entrega a fila de apresentacao, nem exibicao); janela {} s, teto "
             "{} amostras, csv em {}",
             number, window.window_us / 1'000'000, kMaxSamples,
             Common::FS::PathToUTF8String(Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir)));
}

void Recorder::End(u64 title_id, const std::string& title, bool title_known) {
    EndResult end = hub_.End();
    if (!end.ok) {
        LOG_WARNING(Render_Vulkan, "[FrameStats] End without an active session");
        return;
    }
    if (end.partial) {
        LOG_INFO(Render_Vulkan, "{}", FormatWindowLine(*end.partial));
    }
    if (end.work) {
        LOG_INFO(Render_Vulkan, "{}", FormatWorkLine(*end.work, end.partial ? end.partial->index : 0));
    }
    const Session& session = *end.session;
    LOG_INFO(Render_Vulkan, "{}", FormatRefusalLine(session.Refusals()));

    const std::filesystem::path dir = Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    CsvResult csv;
    if (ec) {
        csv.error = Format("could not create the directory %s: %s",
                           Common::FS::PathToUTF8String(dir).c_str(), ec.message().c_str());
    } else {
        if (!title_known) {
            LOG_WARNING(Render_Vulkan, "[FrameStats] title unavailable: the file name uses semtitulo");
        }
        CsvMeta meta;
        meta.header = Format("# frametimes: commit=%s key=EDEN_BACK_THREAD_STATS window_us=%llu "
                             "max_samples=%llu sessao=%u",
                             Common::g_scm_rev, static_cast<unsigned long long>(session.WindowUs()),
                             static_cast<unsigned long long>(kMaxSamples), session.Number());
        meta.tail_us = end.tail_us;
        RealFs fs;
        csv = WriteCsvExclusive(fs, Common::FS::PathToUTF8String(dir),
                                CsvBaseName(LocalDate(), title_known ? title : std::string{},
                                            title_id, session.Number()),
                                session, meta);
    }
    const std::string line = FormatSessionLine(session, session.Windows().size(), end.tail_us, csv);
    if (csv.ok) {
        LOG_INFO(Render_Vulkan, "{}", line);
    } else {
        LOG_ERROR(Render_Vulkan, "{}", line);
    }
}

void Recorder::OnPresent() {
    const PushResult result = hub_.Push();
    if (result.window) {
        LOG_INFO(Render_Vulkan, "{}", FormatWindowLine(*result.window));
    }
    if (result.work && result.window) {
        LOG_INFO(Render_Vulkan, "{}", FormatWorkLine(*result.work, result.window->index));
    }
}

void Recorder::NoteWork(WorkKind kind, u64 duration_us) {
    hub_.NoteWork(kind, duration_us);
}

void Recorder::NoteRefusal(const std::string& message, u64 combination) {
    hub_.NoteRefusal(RefusalClass(message), combination);
}

void Recorder::OnSkipped(SkipReason reason) {
    hub_.Skip(reason);
}

} // namespace VideoCommon::FrameStats
