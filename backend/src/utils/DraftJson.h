#pragma once

#include <json/json.h>

#include "domain/Draft.h"

namespace vdaily::utils {

// Draft schema of docs/api/openapi.yaml.
Json::Value toJson(const domain::Draft& draft);

}  // namespace vdaily::utils
