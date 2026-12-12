#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <coroutine>
#include <memory>
#include <stdexcept>

namespace vdaily::repositories {

// A Drogon transaction commits when its last reference is dropped, and the
// COMMIT runs asynchronously: a handler that just returns may answer before
// the data is durable, and the next request may not see it. NFR-05 needs the
// answer to come after the commit, so callers drop every other reference and
// `co_await commit(std::move(trans))`. Throws when the commit fails.
struct [[nodiscard]] CommitAwaiter : public drogon::CallbackAwaiter<bool> {
    explicit CommitAwaiter(std::shared_ptr<drogon::orm::Transaction> trans) : trans_(std::move(trans)) {}

    void await_suspend(std::coroutine_handle<> handle) {
        trans_->setCommitCallback([this, handle](bool ok) {
            if (ok) {
                setValue(true);
            } else {
                setException(std::make_exception_ptr(std::runtime_error("transaction commit failed")));
            }
            handle.resume();
        });
        trans_.reset();  // the last reference: Drogon sends COMMIT now
    }

   private:
    std::shared_ptr<drogon::orm::Transaction> trans_;
};

inline CommitAwaiter commit(std::shared_ptr<drogon::orm::Transaction> trans) { return CommitAwaiter(std::move(trans)); }

}  // namespace vdaily::repositories
