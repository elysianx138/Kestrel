#include "kestrel/version.hpp"

#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view{argv[1]} == "--version") {
        std::cout << kestrel::version() << '\n';
        return 0;
    }

    std::cerr << "Usage: kestrel --version\n";
    return 1;
}
