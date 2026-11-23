#include <drogon/drogon.h>

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char* argv[]) {
    // stdout is a pipe under docker; force line buffering so logs show up live.
    std::setvbuf(stdout, nullptr, _IOLBF, 0);

    const std::string config_path = (argc > 1) ? argv[1] : "config.json";
    drogon::app().loadConfigFile(config_path);

    // API-only service: never serve files from the working directory.
    drogon::app().setFileTypes({});
    drogon::app().setImplicitPageEnable(false);

    drogon::app().run();
    return EXIT_SUCCESS;
}
