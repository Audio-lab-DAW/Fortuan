#include "frame/icon_refresh.h"
#include <cstdio>
int main(int c, char** v) { std::printf("told: %d\n", fn::frame::refreshIcon(v[1], v[2])); }
