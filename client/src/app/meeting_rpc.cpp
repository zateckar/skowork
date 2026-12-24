#include "app/meeting_rpc.h"
#include "platform/win.h"

namespace wb {

void register_meeting_rpc(RpcRegistry& rpc, std::function<meeting::MeetingService*()> service) {
    const auto svc = [service = std::move(service)]() -> Result<meeting::MeetingService*> {
        meeting::MeetingService* s = service ? service() : nullptr;
        if (!s) return make_error("unavailable", "meeting capture is not running");
        return s;
    };
    const auto done = &rpc_reply;
    rpc.add(methods::meetings_status, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return json{{"available", false}};
        return (*s)->status();
    });
    rpc.add(methods::meetings_sources, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->manual_sources();
    });
    rpc.add(methods::meetings_progress, RpcExposure::ui, [svc](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->progress(jstr(p, "id"));
    });
    rpc.add(methods::meetings_set_language, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->set_language(jstr(p, "language")));
    });
    rpc.add(methods::meetings_transcribe_again, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->transcribe_again(jstr(p, "id"), jstr(p, "language")));
    });
    rpc.add(methods::meetings_stop, RpcExposure::ui, [svc, done](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->stop_capture());
    });
    rpc.add(methods::meetings_capture, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->capture_manual(jstr(p, "source"));
    });
    rpc.add(methods::meetings_transcribe_now, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->transcribe_now(jstr(p, "id")));
    });
    rpc.add(methods::meetings_rename_speaker, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->rename_speaker(jstr(p, "id"), jstr(p, "speaker"), jstr(p, "name")));
    });
    rpc.add(methods::meetings_restore_echo, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->restore_echo(jstr(p, "id"), jint(p, "start_ms", -1)));
    });
    rpc.add(methods::meetings_add_term, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->add_term(jstr(p, "term")));
    });
    rpc.add(methods::meetings_remove_term, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->remove_term(jstr(p, "term")));
    });
    rpc.add(methods::meetings_remove_series, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->remove_series(jstr(p, "id")));
    });
    rpc.add(methods::meetings_forget, RpcExposure::ui, [svc, done](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return done((*s)->forget(jstr(p, "id")));
    });
}

void register_dictation_rpc(RpcRegistry& rpc, std::function<meeting::DictationService*()> service) {
    const auto svc = [service = std::move(service)]() -> Result<meeting::DictationService*> {
        meeting::DictationService* s = service ? service() : nullptr;
        if (!s) return make_error("unavailable", "dictation is not running");
        return s;
    };
    rpc.add(methods::dictation_start, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->start();
    });
    rpc.add(methods::dictation_stop, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->stop();
    });
    rpc.add(methods::dictation_cancel, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        if (Status st = (*s)->cancel(); !st) return st.error();
        return json::object();
    });
}

void register_speech_rpc(RpcRegistry& rpc, std::function<meeting::SpeechInstaller*()> service) {
    const auto svc = [service = std::move(service)]() -> Result<meeting::SpeechInstaller*> {
        meeting::SpeechInstaller* s = service ? service() : nullptr;
        if (!s) return make_error("unavailable", "speech setup is not running");
        return s;
    };
    rpc.add(methods::speech_status, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        return (*s)->status();
    });
    rpc.add(methods::speech_install, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        if (Status st = (*s)->start_download(); !st) return st.error();
        return json{{"started", true}};
    });
    rpc.add(methods::speech_import, RpcExposure::ui, [svc](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        const std::string path = jstr(p, "path");
        if (path.empty()) return make_error("invalid_params", "path is the package archive to import");
        if (Status st = (*s)->start_import(widen(path)); !st) return st.error();
        return json{{"started", true}};
    });
    // Verify and Repair never record: the microphone is used only by Test microphone and Dictate.
    rpc.add(methods::speech_verify, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        if (Status st = (*s)->start_verify(); !st) return st.error();
        return json{{"started", true}};
    });
    rpc.add(methods::speech_repair, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        if (Status st = (*s)->start_repair(); !st) return st.error();
        return json{{"started", true}};
    });    rpc.add(methods::speech_cancel, RpcExposure::ui, [svc](const json&) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        (*s)->cancel();
        return json::object();
    });
    rpc.add(methods::speech_remove, RpcExposure::ui, [svc](const json& p) -> Result<json> {
        auto s = svc();
        if (!s) return s.error();
        auto removed = (*s)->remove(jstr(p, "version"));
        if (!removed) return removed.error();
        return json{{"removed", *removed}};
    });
}

}  // namespace wb