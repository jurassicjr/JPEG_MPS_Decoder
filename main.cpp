#include <filesystem>
#include <iostream>
#include <ostream>
#include <string>

#include "src/main/Application.h"


int main(const int argc, char *argv[]) {
    if (argc < 2) {
        std::cout << "No arguments provided" << std::endl;
        return 1;
    }

    if (argc == 2 && std::string(argv[1]) == "--self-test") {
        std::string input = "src/resources/Broadway Tower Grayscale.jpg";
        Main::Application application;
        if (const int rc = application.run(input.data()); rc != 0) return rc;

        if (const auto out = std::filesystem::path(input).replace_extension(".ppm"); !std::filesystem::exists(out)) {
            std::cerr << "Self-test failed: output file was not created: " << out.string() << std::endl;
            return 2;
        }
        std::cout << "Self-test passed" << std::endl;
        return 0;
    }

    char *filePath = argv[1];
    Main::Application application;
    return application.run(filePath);
}
