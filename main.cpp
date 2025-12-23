#include <iostream>
#include <ostream>

#include "src/main/Application.h"


int main(const int argc, char *argv[]) {
    if (argc < 2) {
        std::cout << "No arguments provided" << std::endl;
        return 1;
    }
    char *filePath = argv[1];
    const auto application = new Main::Application();
    return application->run(filePath);
}
