#include "utils/UserJson.h"

#include "utils/Json.h"

namespace vdaily::utils {

Json::Value toJson(const domain::User& user) {
    Json::Value out;
    out["id"] = user.id;
    out["tg_id"] = Json::Int64(user.tg_id);
    out["first_name"] = orNull(user.first_name);
    out["timezone"] = orNull(user.timezone);
    out["created_at"] = user.created_at;
    return out;
}

}  // namespace vdaily::utils
