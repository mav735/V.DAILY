#include "utils/DraftJson.h"

#include <string>

namespace vdaily::utils {

Json::Value toJson(const domain::Draft& draft) {
    Json::Value out;
    out["id"] = draft.id;
    out["status"] = std::string(domain::toCode(draft.status));
    out["source"] = draft.source;
    out["question"] = draft.question;
    out["items"] = Json::Value(Json::arrayValue);
    for (const auto& item : draft.items) {
        Json::Value v;
        v["id"] = item.id;
        v["position"] = item.position;
        v["category"] = std::string(domain::toCode(item.category));
        v["fields"] = item.fields;
        v["missing"] = Json::Value(Json::arrayValue);
        for (const auto& m : item.missing) v["missing"].append(m);
        v["edited"] = item.edited;
        out["items"].append(v);
    }
    return out;
}

}  // namespace vdaily::utils
