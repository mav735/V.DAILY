#include "controllers/InternalRemindersController.h"

#include "utils/ErrorResponse.h"

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> InternalRemindersController::due(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalRemindersController::markSent(drogon::HttpRequestPtr,
                                                                            std::string) const {
    co_return utils::notImplemented();
}

}  // namespace vdaily::controllers
