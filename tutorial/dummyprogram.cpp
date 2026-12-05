#include <unistd.h>

#include <cstdio>
#include <iostream>
#include <string>

int main() {
    int varInt = 123456;
    std::string varString = "Default String";
    char varCh = 'a';
    char arrChar[128] = "Long char array right there ->";
    int* ptr2int = &varInt;
    int** ptr2ptr = &ptr2int;
    int*** ptr2ptr2 = &ptr2ptr;

    while (true) {
        std::cout << "pid        " << getpid() << '\n';
        std::cout << "varInt     " << &varInt << " = " << varInt << '\n';
        // MemoryEditor writes characters, not std::string objects, so the address shown is
        // that of the character data. It is printed with c_str() because the string's stored
        // length doesn't change when you write a shorter string over it.
        std::cout << "varString  " << static_cast<const void*>(varString.data()) << " = " << varString.c_str()
                  << '\n';
        std::cout << "varCh      " << static_cast<void*>(&varCh) << " = " << varCh << '\n';
        std::cout << "arrChar    " << static_cast<void*>(arrChar) << " = " << arrChar << '\n';
        std::cout << "ptr2int    " << &ptr2int << " = " << ptr2int << '\n';
        std::cout << "ptr2ptr    " << &ptr2ptr << " = " << ptr2ptr << '\n';
        std::cout << "ptr2ptr2   " << &ptr2ptr2 << " = " << ptr2ptr2 << "  (***ptr2ptr2 = " << ***ptr2ptr2
                  << ")\n";
        std::cout << "Press ENTER to print again." << std::endl;
        if (std::cin.get() == EOF) break;
        std::cout << "------------------\n";
    }
    return 0;
}
