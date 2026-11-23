#include "controllers/InternalDraftsController.h"

#include "utils/ErrorResponse.h"

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromText(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromVoice(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::get(drogon::HttpRequestPtr, std::string) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::patchItem(drogon::HttpRequestPtr, std::string,
                                                                          std::string) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::clarify(drogon::HttpRequestPtr, std::string) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::confirm(drogon::HttpRequestPtr, std::string) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::cancel(drogon::HttpRequestPtr, std::string) const {
    co_return utils::notImplemented();
}

}  // namespace vdaily::controllers
