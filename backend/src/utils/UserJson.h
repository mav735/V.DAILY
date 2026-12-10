#pragma once

#include <json/json.h>

#include "domain/User.h"

namespace vdaily::utils {

// User schema of docs/api/openapi.yaml.
Json::Value toJson(const domain::User& user);

}  // namespace vdaily::utils
