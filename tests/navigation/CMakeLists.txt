# Tests of the navigation rules of the bots. They need no server and no game data:
#   cmake -S tests/navigation -B build-tests && cmake --build build-tests && ctest --test-dir build-tests
cmake_minimum_required(VERSION 3.20)
project(AscEmuNavigationTest CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(BOTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../src/world/Management/Bots)
add_executable(NavigationTest NavigationTest.cpp ${BOTS_DIR}/BotNavigation.cpp)
target_include_directories(NavigationTest PRIVATE ${BOTS_DIR})

add_executable(GoalTest GoalTest.cpp ${BOTS_DIR}/BotGoals.cpp ${BOTS_DIR}/BotStock.cpp)
target_include_directories(GoalTest PRIVATE ${BOTS_DIR})

enable_testing()
add_test(NAME navigation COMMAND NavigationTest)
add_test(NAME goals COMMAND GoalTest)
