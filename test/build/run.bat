
del .\googletest_test.exe

cmake -G "MinGW Makefiles" ..
mingw32-make

.\googletest_test.exe