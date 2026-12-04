#include "repositories/HealthRepository.h"

namespace vdaily::repositories {

drogon::Task<void> HealthRepository::pingCoro() {
    co_await db_->execSqlCoro("SELECT 1");
}

}  // namespace vdaily::repositories
