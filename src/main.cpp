#include "device.h"
#include <iostream>

bool onFound(char* com) {
    std::cout << "Found: " << com << std::endl;
    return true;
}

int main() {
    if (DeviceConnect(onFound, -1)) {
        std::cout << "Connected!\n";
    }
    else {
        std::cout << "Device not found.\n";
    }
    DeviceClose();
    return 0;
}