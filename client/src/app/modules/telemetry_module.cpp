// client/telemetry (add-telemetry-and-admin): the buffer with its own key, its uploads, Crash Reports and the hourly
// samples. Uploads go to the ingest named at registration.
#include "app/build_info.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/strings.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "eval/setting.h"
#include "platform/crash.h"
#include "platform/win.h"
#include "storage/keystore.h"
#include "telemetry/service.h"

#include <psapi.h>

#include <fstream>

namespace wb {
namespace {

class TelemetryModule final : public HostModule {
public:
    explicit TelemetryModule(ModuleContext& host) : HostModule(host, module_names::telemetry, {module_names::storage}) {}

    void register_rpc() override {
        // The Telemetry viewer (client/telemetry Telemetry Viewer): the level, its source and the last 30 days of records.
        host_.rpc.add(methods::telemetry_view, RpcExposure::ui_and_pipe, [this](const json&) -> Result<json> {
            const auto t = svc_.telemetry.get();
            if (!t) return make_error("unavailable", "telemetry is not available");
            json v = t->view();
            const auto policy = host_.policy();
            v["evaluation_export"] = policy && eval::export_enabled(*policy);  // client/evaluation Evaluation Setting
            return v;
        });
        host_.rpc.add(methods::telemetry_crash_delete, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto t = svc_.telemetry.get();
            if (!t) return make_error("unavailable", "telemetry is not available");
            if (Status s = t->delete_crash(jstr(p, "id")); !s) return s.error();
            return t->view();
        });
#ifdef SKOWORK_DEV_ENDPOINTS
        // Writes a held crash dump to a file for a debugger (development builds only).
        host_.rpc.add(methods::dev_crash_dump, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto t = svc_.telemetry.get();
            if (!t) return make_error("unavailable", "telemetry is not available");
            const auto bytes = t->crash_dump(jstr(p, "id"));
            if (bytes.empty()) return make_error("not_found", "no held dump");
            std::ofstream out(std::filesystem::path(widen(jstr(p, "path"))), std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!out) return make_error("io", "could not write the dump");
            return json{{"bytes", bytes.size()}};
        });
#endif
    }

    Status start() override {
        KeyStore keys(host_.data().keys());
        if (Status s = keys.load(); !s) return make_error("storage", "key store: " + s.error().message);
        auto key = keys.get_or_create("telemetry-buffer.db");
        if (!key) return make_error("storage", "telemetry key: " + key.error().message);
        telemetry::TelemetryEnv env;
        env.policy = [this] { return host_.policy(); };
        env.send = [this](const std::string& body) {
            CallOptions o;
            o.content_type = std::string(telemetry::kOtlpContentType);
            return upload("/v1/logs", body, o);
        };
        env.send_crash = [this](const json& meta, const std::string& dump) {
            CallOptions o;
            o.content_type = "application/octet-stream";
            for (const char* k : {"id", "process", "exception_code", "module", "installation_id"})
                o.headers.emplace_back(std::string("x-skowork-crash-") + k, jstr(meta, k));
            return upload("/v1/crashes", dump, o);
        };
        env.installation_id = [this] {
            const auto c = svc_.channel.get();
            return c ? c->installation_id() : std::string{};
        };
        env.version = kVersion;
        env.channel = kChannel;
        env.os_build = os_build();
        auto t = telemetry::TelemetryService::open(host_.data().file("telemetry-buffer.db"), *key, std::move(env));
        if (!t) return make_error("storage", "telemetry buffer: " + t.error().message);
        telemetry_ = publish<telemetry::TelemetryService>(svc_.telemetry, std::move(*t));
        // Crash Reports (design D4): the core's own handler, and the dumps it left when it last crashed.
        crash::install(host_.data().root() / "crashes", "core");
        crash::set_enabled(telemetry_->crash_reports_enabled());
        telemetry_->import_pending(host_.data().root() / "crashes");
        return {};
    }

    void tick(unsigned t) override {
        crash::set_enabled(telemetry_->crash_reports_enabled());
        // Batches every 60 seconds or 500 records (design D3); a footprint sample every hour.
        if (t % 5 == 3 && !flushing_ && telemetry_->flush_due()) {
            flushing_ = true;
            host_.pool.post([this] {
                if (Status s = telemetry_->flush(); !s && s.error().code != "offline" && s.error().code != "retry_after")
                    log::warn(kAppLog, "telemetry upload: " + s.error().message);
                flushing_ = false;
            });
        }
        if (t % 3600 == 600) {
            PROCESS_MEMORY_COUNTERS pmc{};
            pmc.cb = sizeof pmc;
            if (::GetProcessMemoryInfo(::GetCurrentProcess(), &pmc, sizeof pmc))
                telemetry_->emit(telemetry::Event::client_footprint,
                                 {{telemetry::Attr::process_working_set_mb, static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0)}});
        }
    }

    void on_release() override { telemetry_.reset(); }

    void add_status(json& j) const override {
        const auto t = svc_.telemetry.get();
        j["telemetry"] = t ? json{{"level", telemetry::to_string(t->level())}, {"source", t->level_source()},
                                  {"content_active", t->content_active()}, {"pending", t->pending()}}
                           : json{{"level", "unavailable"}, {"content_active", false}};
    }

private:
    Result<HttpResponse> upload(const std::string& path, const std::string& body, const CallOptions& o) {
        const auto channel = svc_.channel.get();
        const auto cp = svc_.control_plane.get();
        const std::string base = channel && channel->connected() ? channel->services().telemetry : std::string{};
        if (base.empty() || !cp) return make_error("offline", "not connected to the control plane");
        return cp->call("POST", base + path, body, o);
    }

    std::shared_ptr<telemetry::TelemetryService> telemetry_;
    std::atomic<bool> flushing_{false};
};

}  // namespace

std::unique_ptr<CapabilityModule> make_telemetry_module(ModuleContext& host) { return std::make_unique<TelemetryModule>(host); }

}  // namespace wb
