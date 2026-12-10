rd /s /q .\build
mkdir build && cd build

cmake -G "MinGW Makefiles" ..
mingw32-make

.\googletest_test.exe