#include "shell/action_runner.h"

#include "shell/shell.h"

namespace wb::shell {

void ActionRunner::run(const std::string& id, const std::string& method, const json& params,
                       std::function<void(const json&)> done, std::function<bool()> current) {
    if (running_) return;
    running_ = id;
    set_error_(id, std::nullopt);
    std::weak_ptr<int> alive = alive_;
    shell_.call(method, params, [this, alive, id, done = std::move(done), current = std::move(current)](Result<json> r) {
        if (!alive.lock()) return;
        running_.reset();
        if (current && !current()) {
            rebuild_();
            return;
        }
        if (!r) {
            const std::u16string error = ui::to_utf16(r.error().message);
            set_error_(id, error);
            shell_.announce(shell_.error_text(error));
        } else if (done) {
            done(*r);
            if (!alive.lock()) return;  // done may leave the view (Save as note opens the Knowledge view)
        }
        rebuild_();
    });
    rebuild_();
}

}  // namespace wb::shell
