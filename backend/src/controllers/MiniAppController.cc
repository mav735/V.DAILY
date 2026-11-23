#include "controllers/MiniAppController.h"

#include "utils/ErrorResponse.h"

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> MiniAppController::me(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::setTimezone(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::today(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::calendar(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::expenses(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

}  // namespace vdaily::controllers
