#include <drogon/drogon.h>
#include <drogon/orm/DbConfig.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "config/AppConfig.h"
#include "services/DraftService.h"
#include "utils/ErrorResponse.h"

namespace {

bool originAllowed(const std::string& origin) {
    const auto& allow = vdaily::config::AppConfig::instance().cors_allowed_origins;
    return !origin.empty() && std::find(allow.begin(), allow.end(), origin) != allow.end();
}

void addCorsHeaders(const drogon::HttpResponsePtr& resp, const std::string& origin) {
    resp->addHeader("Access-Control-Allow-Origin", origin);
    resp->addHeader("Vary", "Origin");
    resp->addHeader("Access-Control-Allow-Methods", "GET, PUT, OPTIONS");
    resp->addHeader("Access-Control-Allow-Headers", "Authorization, Content-Type");
    resp->addHeader("Access-Control-Max-Age", "600");
}

// Stable code for an error Drogon produced itself.
const char* errorCode(drogon::HttpStatusCode status) {
    switch (status) {
        case drogon::k400BadRequest: return "BAD_REQUEST";
        case drogon::k404NotFound: return "NOT_FOUND";
        case drogon::k405MethodNotAllowed: return "METHOD_NOT_ALLOWED";
        default: return static_cast<int>(status) >= 500 ? "INTERNAL_ERROR" : "REQUEST_REJECTED";
    }
}

// LOG_LEVEL (TRACE, DEBUG, INFO, WARN, ERROR) overrides config.json per environment.
void applyLogLevelFromEnv() {
    const char* raw = std::getenv("LOG_LEVEL");
    if (raw == nullptr || *raw == '\0') return;
    const std::string level = raw;
    if (level == "TRACE") drogon::app().setLogLevel(trantor::Logger::kTrace);
    else if (level == "DEBUG") drogon::app().setLogLevel(trantor::Logger::kDebug);
    else if (level == "INFO") drogon::app().setLogLevel(trantor::Logger::kInfo);
    else if (level == "WARN") drogon::app().setLogLevel(trantor::Logger::kWarn);
    else if (level == "ERROR") drogon::app().setLogLevel(trantor::Logger::kError);
    else LOG_WARN << "unknown LOG_LEVEL '" << level << "', keeping config.json level";
}

}  // namespace

int main(int argc, char* argv[]) {
    // stdout is a pipe under docker; force line buffering so logs show up live.
    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    const std::string config_path = (argc > 1) ? argv[1] : "config.json";
    drogon::app().loadConfigFile(config_path);
    try {
        vdaily::config::AppConfig::load();
    } catch (const std::exception& e) {
        LOG_FATAL << "backend: bad configuration: " << e.what();
        return EXIT_FAILURE;
    }
    applyLogLevelFromEnv();

    // Register the database before run(): handlers fetch it by name "default".
    {
        const auto& cfg = vdaily::config::AppConfig::instance();
        drogon::orm::PostgresConfig pg{
            /*host*/ cfg.db_host,
            /*port*/ static_cast<unsigned short>(cfg.db_port),
            /*databaseName*/ cfg.db_name,
            /*username*/ cfg.db_user,
            /*password*/ cfg.db_password,
            /*connectionNumber*/ static_cast<size_t>(cfg.db_connections),
            /*name*/ "default",
            /*isFast*/ false,
            /*characterSet*/ "",
            /*timeout*/ 5.0,
            /*autoBatch*/ false,
            /*connectOptions*/ {},
        };
        drogon::app().addDbClient(pg);
    }

    // API-only service: never serve files from the working directory.
    drogon::app().setFileTypes({});
    drogon::app().setImplicitPageEnable(false);
    // Do not advertise the framework and its version.
    drogon::app().enableServerHeader(false);
    drogon::app().setCustom404Page(
        vdaily::utils::makeError(drogon::k404NotFound, "NOT_FOUND", "No such endpoint."), false);

    // Uncaught exceptions become a JSON 500; details stay in the log only.
    drogon::app().setExceptionHandler(
        [](const std::exception& e, const drogon::HttpRequestPtr& req,
           std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
            LOG_ERROR << "unhandled exception on " << req->methodString() << " " << req->getPath()
                      << ": " << e.what();
            callback(vdaily::utils::makeError(drogon::k500InternalServerError, "INTERNAL_ERROR",
                                              "An internal error occurred."));
        });

    // CORS preflight for the Mini App, answered before routing.
    drogon::app().registerSyncAdvice([](const drogon::HttpRequestPtr& req) -> drogon::HttpResponsePtr {
        if (req->getMethod() != drogon::Options) return {};
        const std::string& origin = req->getHeader("Origin");
        if (!originAllowed(origin)) return {};
        auto resp = drogon::HttpResponse::newHttpResponse();
        resp->setStatusCode(drogon::k204NoContent);
        addCorsHeaders(resp, origin);
        return resp;
    });

    drogon::app().registerPreSendingAdvice(
        [](const drogon::HttpRequestPtr& req, const drogon::HttpResponsePtr& resp) {
            resp->addHeader("X-Content-Type-Options", "nosniff");
            resp->addHeader("Referrer-Policy", "no-referrer");
            // Every answer is personal data or an error: never cache it.
            resp->addHeader("Cache-Control", "no-store");
            // Errors Drogon answers itself (404, 405) are HTML; give every
            // error the same {"code","message"} body. (413 bypasses advices.)
            if (static_cast<int>(resp->getStatusCode()) >= 400 && resp->contentType() != drogon::CT_APPLICATION_JSON) {
                const auto status = resp->getStatusCode();
                const auto json = vdaily::utils::makeError(status, errorCode(status), "Request rejected.");
                resp->setBody(std::string(json->getBody()));
                resp->setContentTypeCode(drogon::CT_APPLICATION_JSON);
            }
            // NFR-10: TLS ends at the reverse proxy; pin HTTPS only when the
            // external request really arrived over it.
            if (req->getHeader("X-Forwarded-Proto") == "https") {
                resp->addHeader("Strict-Transport-Security", "max-age=31536000; includeSubDomains");
            }
            const std::string& origin = req->getHeader("Origin");
            if (req->getMethod() != drogon::Options && originAllowed(origin)) {
                addCorsHeaders(resp, origin);
            }
        });

    // Undecided drafts are deleted once expired (docs/data-model.md).
    drogon::app().registerBeginningAdvice([] {
        const double every = static_cast<double>(vdaily::config::AppConfig::instance().draft_purge_interval.count());
        drogon::app().getLoop()->runEvery(every, [] {
            drogon::async_run([]() -> drogon::Task<> {
                try {
                    vdaily::services::DraftService drafts{drogon::app().getDbClient("default")};
                    const std::size_t purged = co_await drafts.purgeExpired();
                    if (purged > 0) LOG_INFO << "purged " << purged << " expired drafts";
                } catch (const std::exception& e) {
                    LOG_ERROR << "expired draft purge failed: " << e.what();
                }
            });
        });
    });

    drogon::app().run();
    return EXIT_SUCCESS;
}
