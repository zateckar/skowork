// app.db, the storage quota and "Delete everything" (client/local-storage).
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/strings.h"
#include "identity/token_manager.h"
#include "knowledge/knowledge_service.h"
#include "platform/win.h"
#include "storage/app_store.h"
#include "storage/database.h"
#include "storage/keystore.h"
#include "storage/withdrawal_outbox.h"

#include <cmath>
#include <limits>

namespace wb {
namespace {

class StorageModule final : public HostModule {
public:
    explicit StorageModule(ModuleContext& host) : HostModule(host, module_names::storage) {}

    void register_rpc() override {
        host_.rpc.add(methods::storage_usage, RpcExposure::ui, [this](const json&) -> Result<json> {
            const StorageUsage u = measure_storage(host_.data().root());
            json cats = json::object();
            for (const auto& [k, v] : u.by_category) cats[k] = v;
            return json{{"total", u.total}, {"max", host_.quota.max_bytes()}, {"categories", cats}};
        });
        host_.rpc.add(methods::storage_delete_everything, RpcExposure::ui, [this](const json& p) { return delete_everything(p); });
    }

    Status start() override {
        // Also a policy accepted while quitting: its storage.root is recorded now, and the next start moves the profile.
        on_until_release<events::PolicyChanged>([this](const events::PolicyChanged& e) { policy_changed(e.policy.get()); });
        const auto fail = [this](const std::string& what) {
            error_ = what;
            log::error(kAppLog, error_);
            return make_error("storage", error_);  // the tray still runs; what needs storage stays off
        };
        KeyStore keys(host_.data().keys());
        if (Status s = keys.load(); !s) return fail("key store: " + s.error().message);
        // Downgrade gate (improve-proactive-durable-work design, Downgrade gate): the key lives under kAppDbKey, so a
        // client from before the operation ledger cannot open app.db and retry work whose effect is unknown.
        auto key = keys.get_adopting(kAppDbKey, "app.db");
        if (!key) return fail("key: " + key.error().message);
        auto db = open_and_migrate(host_.data().file("app.db"), *key, app_migrations(), migration_);
        if (!db) return fail("app.db: " + db.error().message);
        if (migration_.degraded) log::error(kAppLog, "app.db migration failed; running read-only: " + migration_.failure);
        store_ = publish(svc_.store, std::make_shared<AppStore>(std::move(*db)));
        return {};
    }

    void tick(unsigned t) override {
        if (t % 600 == 30) check_quota();  // every 10 minutes (client/local-storage Storage Quota)
    }

    void on_release() override { store_.reset(); }

    void add_status(json& j) const override {
        const auto store = svc_.store.get();
        j["storage"] = {{"read_only", store ? store->read_only() : true},
                        {"degraded", migration_.degraded},
                        {"error", error_.empty() ? migration_.failure : error_},
                        {"pending_remote_removals", host_.pending_remote_removals.load()},
                        {"root", narrow(host_.data().root().wstring())}};
    }

private:
    void policy_changed(const policy::EffectivePolicy* p) {
        const json* max = p ? p->find("storage.max_size_gb") : nullptr;
        std::uint64_t bytes = kDefaultQuotaBytes;
        if (max && max->is_number()) {
            const double gb = max->get<double>();
            const long double wanted = static_cast<long double>(gb) * (1ull << 30);
            if (std::isfinite(gb) && gb >= 0 && wanted < static_cast<long double>(std::numeric_limits<std::uint64_t>::max()))
                bytes = static_cast<std::uint64_t>(wanted);
        }
        host_.quota.set_max_bytes(bytes);
        check_quota();
        // policy.storage.root (client/local-storage Data Location In User Profile): recorded now, the profile moves at
        // the next start. A --data-root override (tests, diagnostics) never touches the managed root.
        if (!p || host_.launch.data_root) return;
        std::wstring wanted = widen(p->string("storage.root", ""));
        if (!wanted.empty()) {
            std::wstring expanded(32'768, L'\0');
            const DWORD n = ::ExpandEnvironmentStringsW(wanted.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
            wanted = n > 0 && n <= expanded.size() ? expanded.substr(0, n - 1) : std::wstring{};
        }
        const bool requested = !trim(p->string("storage.root", "")).empty();
        if (requested && wanted.empty()) log::warn(kAppLog, "policy.storage.root cannot be expanded; the data root stays");
        else if (Status s = DataRoot::set_policy_root(requested ? std::optional<std::filesystem::path>(wanted) : std::nullopt); !s)
            log::warn(kAppLog, "policy.storage.root is not used: " + s.error().message);
    }

    void check_quota() {
        host_.pool.post([this] {
            StorageUsage u;
            const bool was_paused = host_.quota.indexing_paused();
            const QuotaState q = host_.quota.check(host_.data().root(), [this] {
                std::error_code ec;
                std::filesystem::remove_all(host_.data().cache(), ec);
            }, u);
            if (was_paused && q == QuotaState::normal)
                if (const auto k = svc_.knowledge.get()) k->wake();
            if (q != QuotaState::normal) log::warn(kAppLog, "storage quota at or above 90%; indexing paused");
        });
    }

    Result<json> delete_everything(const json& p) {
        if (!jbool(p, "confirm")) return make_error("confirmation_required", "confirm must be true");
        std::vector<std::string> pending;
        const auto knowledge = svc_.knowledge.get();
        if (knowledge) {
            auto ids = knowledge->withdraw_for_delete_all();
            if (!ids) return ids.error();
            pending = std::move(*ids);
        } else {
            std::error_code ec;
            const bool has_knowledge = std::filesystem::exists(host_.data().file("kg.db"), ec);
            if (ec || has_knowledge)
                return make_error("unavailable", "Knowledge could not be checked for shared items. Try again after knowledge is available.");
        }
        // The durable wipe intent and the removals still pending, bound to this account, are written before sign-out
        // and outside the stores being erased (client/local-storage Pending Shared Data Removal).
        const auto tokens = svc_.tokens.get();
        const std::string subject = tokens ? tokens->subject() : std::string{};
        if (auto s = WithdrawalOutbox(host_.data().file("withdrawals.dpapi"))
                         .stage_wipe(host_.config.idp_issuer, host_.config.control_plane_url, subject, pending);
            !s) {
            if (knowledge) knowledge->cancel_delete_all();
            log::warn(kAppLog, "delete everything: pending removals could not be recorded: " + s.error().message);
            return make_error("remote_pending",
                              "Pending removal of shared knowledge could not be recorded. Nothing has been deleted and you are still signed in.");
        }
        host_.pending_remote_removals = static_cast<int>(pending.size());
        if (tokens) (void)tokens->sign_out();
        host_.wipe_on_exit = true;
        host_.quit(true);  // the user explicitly requested deletion of all local data
        return json{{"ok", true}};
    }

    std::shared_ptr<AppStore> store_;
    MigrationOutcome migration_;
    std::string error_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_storage_module(ModuleContext& host) { return std::make_unique<StorageModule>(host); }

}  // namespace wb
