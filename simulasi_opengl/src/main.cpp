#include "application/Application.hpp"
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    std::string root = SIM_PROJECT_ROOT;
    std::string captureDir;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--capture-shots" && i + 1 < argc) {
            captureDir = argv[++i];
        } else if (a == "--root" && i + 1 < argc) {
            root = argv[++i];
        }
    }

    sim::Application app;
    if (!app.init(root)) {
        std::cerr << "Failed to initialize OrangeSorterSimulator.\n";
        return 1;
    }

    int rc = captureDir.empty() ? app.runInteractive() : app.runCaptureShots(captureDir);
    app.shutdown();
    return rc;
}
