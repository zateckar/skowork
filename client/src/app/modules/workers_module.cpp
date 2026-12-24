// The worker processes for indexing, extraction and speech (client/desktop-host).
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "host/workers.h"
#include "platform/win.h"

namespace wb {
namespace {

class WorkersModule final : public HostModule {
public:
    explicit WorkersModule(ModuleContext& host) : HostModule(host, module_names::workers) {}

    Status start() override {
        WorkerHost::Options opt;
        opt.worker_exe = exe_dir() / L"skowork-worker.exe";
        opt.crash_dir = [this] { return crash_dir(host_); };
        opt.on_crash = [this](const std::filesystem::path& d, const std::string& p) { on_crash(host_, d, p); };
        workers_ = publish(svc_.workers, std::make_shared<WorkerHost>(std::move(opt)));
#ifdef SKOWORK_DEV_ENDPOINTS
        // Test hooks for end-to-end tests (development builds only).
        host_.rpc.add(methods::dev_worker, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto role = parse_worker_role(jstr(p, "role"));
            if (!role) return make_error("invalid_argument", "unknown worker role");
            auto res = workers_->call(*role, jstr(p, "method"), p.contains("params") ? p["params"] : json::object());
            if (!res) return res.error();
            return json{{"result", *res}, {"pid", workers_->pid(*role)}};
        });
        host_.rpc.add(methods::dev_worker_pid, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto role = parse_worker_role(jstr(p, "role"));
            if (!role) return make_error("invalid_argument", "unknown worker role");
            return json{{"pid", workers_->pid(*role)}};
        });
#endif
        return {};
    }

    void on_stop() override {
        if (workers_) workers_->shutdown();
    }
    void on_release() override { workers_.reset(); }

private:
    std::shared_ptr<WorkerHost> workers_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_workers_module(ModuleContext& host) { return std::make_unique<WorkersModule>(host); }

}  // namespace wb
