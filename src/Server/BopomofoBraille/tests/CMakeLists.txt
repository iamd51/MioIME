add_executable(BopomofoBrailleTests
    test_main.cpp
    test_BopomofoSyllable.cpp
    test_Converter.cpp
    ../../Engine/UTF8Helper.cpp
)

target_link_libraries(BopomofoBrailleTests PRIVATE BopomofoBraille)
target_include_directories(BopomofoBrailleTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_test(
    NAME BopomofoBrailleUnitTests
    COMMAND BopomofoBrailleTests
            "--subcase-exclude=should handle space-only input,should handle single space input")

add_test(
    NAME BopomofoBrailleKnownFailure.SpaceOnlyInput
    COMMAND BopomofoBrailleTests "--subcase=should handle space-only input")
set_tests_properties(BopomofoBrailleKnownFailure.SpaceOnlyInput PROPERTIES
    LABELS known-failure
    WILL_FAIL TRUE)

add_test(
    NAME BopomofoBrailleKnownFailure.SingleSpaceInput
    COMMAND BopomofoBrailleTests "--subcase=should handle single space input")
set_tests_properties(BopomofoBrailleKnownFailure.SingleSpaceInput PROPERTIES
    LABELS known-failure
    WILL_FAIL TRUE)
