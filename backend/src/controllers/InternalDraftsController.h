#pragma once

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

#include <string>

namespace vdaily::controllers {

// A draft is one incoming message turned into proposed entries that wait for
// the user's decision. Nothing reaches the entry tables before confirm (FR-08).
// Called only by the tgbot (InternalAuthFilter).
class InternalDraftsController : public drogon::HttpController<InternalDraftsController> {
   public:
    METHOD_LIST_BEGIN
    // FR-02, FR-04, FR-05, FR-06, FR-10, FR-27: text -> proposed entries, or
    // the answer to the user's open draft (FR-07, FR-10).
    ADD_METHOD_TO(InternalDraftsController::createFromText, "/v1/internal/drafts", drogon::Post,
                  "vdaily::filters::InternalAuthFilter");
    // FR-03, FR-26, FR-27: voice file -> transcript -> same pipeline as text.
    ADD_METHOD_TO(InternalDraftsController::createFromVoice, "/v1/internal/drafts/voice",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    ADD_METHOD_TO(InternalDraftsController::get, "/v1/internal/drafts/{id}", drogon::Get,
                  "vdaily::filters::InternalAuthFilter");
    // FR-07: edit the category or a field of one proposed entry.
    ADD_METHOD_TO(InternalDraftsController::patchItem, "/v1/internal/drafts/{id}/items/{item_id}",
                  drogon::Patch, "vdaily::filters::InternalAuthFilter");
    // FR-10: answer to a clarification question (missing amount, timezone...).
    ADD_METHOD_TO(InternalDraftsController::clarify, "/v1/internal/drafts/{id}/clarify",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    // FR-07: «Исправить» - the next message is a correction in words.
    ADD_METHOD_TO(InternalDraftsController::correct, "/v1/internal/drafts/{id}/correct",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    // FR-08, FR-11, FR-12: save every entry of the draft, idempotently.
    ADD_METHOD_TO(InternalDraftsController::confirm, "/v1/internal/drafts/{id}/confirm",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    // FR-09: drop the whole draft.
    ADD_METHOD_TO(InternalDraftsController::cancel, "/v1/internal/drafts/{id}/cancel",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> createFromText(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> createFromVoice(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> get(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> patchItem(drogon::HttpRequestPtr req, std::string id,
                                                    std::string item_id) const;
    drogon::Task<drogon::HttpResponsePtr> clarify(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> correct(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> confirm(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> cancel(drogon::HttpRequestPtr req, std::string id) const;
};

}  // namespace vdaily::controllers
