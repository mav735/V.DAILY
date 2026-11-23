#include "controllers/InternalUsersController.h"

#include "utils/ErrorResponse.h"

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> InternalUsersController::start(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalUsersController::setTimezone(drogon::HttpRequestPtr,
                                                                           std::int64_t) const {
    co_return utils::notImplemented();
}

}  // namespace vdaily::controllers
