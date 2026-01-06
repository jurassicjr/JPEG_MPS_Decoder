#include <filesystem>
#include <iostream>
#include <ostream>
#include <string>

#include "src/main/Application.h"


int main(const int argc, char *argv[]) {
    if (argc < 2) {
        std::cout << "Usage: " << std::endl;
        std::cout << "  " << argv[0] << " <image_path> [--parallel]" << std::endl;
        std::cout << "  " << argv[0] << " --self-test [--parallel]" << std::endl;
        std::cout << "\nOptions:" << std::endl;
        std::cout << "  --parallel    Enable CPU parallelization (default: sequential)" << std::endl;
        return 1;
    }

    // Check for parallel mode flag
    bool parallel_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--parallel") {
            parallel_mode = true;
            break;
        }
    }

    if (argc >= 2 && std::string(argv[1]) == "--self-test") {
        std::string input = "src/resources/Broadway Tower Grayscale.jpg";
        Main::Application application;
        std::cout << "Running self-test in " << (parallel_mode ? "parallel" : "sequential") << " mode" << std::endl;
        if (const int rc = application.run(input.data(), parallel_mode); rc != 0) return rc;

        if (const auto out = std::filesystem::path(input).replace_extension(".ppm"); !std::filesystem::exists(out)) {
            std::cerr << "Self-test failed: output file was not created: " << out.string() << std::endl;
            return 2;
        }
        std::cout << "Self-test passed" << std::endl;
        return 0;
    }

    char *filePath = argv[1];
    Main::Application application;
    std::cout << "Decoding in " << (parallel_mode ? "parallel" : "sequential") << " mode" << std::endl;
    return application.run(filePath, parallel_mode);
}
