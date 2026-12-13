#include <iostream>

int main(int argc, char* argv[])
{
    std::cout << "Hello from NEXUS Native Worker\n";

    std::cout << "Arguments received:\n";

    for (int a = 1; a < argc; a++)
    {
        std::cout << argv[a] << "\n";
    }

    return 0;
}
