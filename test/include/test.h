
#include <iostream>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

int Sum(int a, int b);

class CStudent
{
public:
    virtual int GetAge(void) = 0;
};

class CStudentMock: public CStudent
{
public:
    MOCK_METHOD(int, GetAge, (), (override));
};


