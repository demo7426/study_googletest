#include "gmock/gmock.h"
#include "gtest/gtest.h"

#include "test.h"

TEST(test_unittest, sum_1_and_2)
{
    int a = 1;
    int b = 2;

    EXPECT_EQ(Sum(a, b), a + b);
}

TEST(test_unittest, sum_2_and_3)
{
    int a = 2;
    int b = 3;

    EXPECT_EQ(Sum(a, b), a + b);
}

TEST(test_unittest, CMy_Student)
{
    int nDatas[] = { 100, 200 , 300};

    CStudentMock cStudentMock;

    EXPECT_CALL(cStudentMock, GetAge())
        .Times(3)
        .WillOnce(::testing::Return(nDatas[0]))
        .WillOnce(::testing::Return(nDatas[1]))
        .WillRepeatedly(::testing::Return(nDatas[2]));

    EXPECT_EQ(cStudentMock.GetAge(), nDatas[0]);
    EXPECT_EQ(cStudentMock.GetAge(), nDatas[1]);
    EXPECT_EQ(cStudentMock.GetAge(), nDatas[2]);
}


