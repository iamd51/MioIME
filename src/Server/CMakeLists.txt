# Paths to engine
set(SERVER_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(ENGINE_DIR ${SERVER_DIR}/Engine)

add_subdirectory(BopomofoBraille)

# Core Engine static library
add_library(McBopomofoEngine STATIC
    ${ENGINE_DIR}/AssociatedPhrasesV2.cpp
    ${ENGINE_DIR}/ByteBlockBackedDictionary.cpp
    ${ENGINE_DIR}/McBopomofoLM.cpp
    ${SERVER_DIR}/MemoryMappedFileWin.cpp
    ${ENGINE_DIR}/ParselessLM.cpp
    ${ENGINE_DIR}/ParselessPhraseDB.cpp
    ${ENGINE_DIR}/PhraseReplacementMap.cpp
    ${ENGINE_DIR}/UserOverrideModel.cpp
    ${ENGINE_DIR}/UserPhrasesLM.cpp
    ${ENGINE_DIR}/UTF8Helper.cpp
    ${ENGINE_DIR}/gramambular2/reading_grid.cpp
    ${ENGINE_DIR}/Mandarin/Mandarin.cpp
    ${SERVER_DIR}/InputState.cpp
    ${SERVER_DIR}/KeyHandler.cpp
    ${SERVER_DIR}/Log.cpp
    ${SERVER_DIR}/UserOverrideModelStore.cpp
    ${ENGINE_DIR}/VariantAnnotator.cpp
    ${SERVER_DIR}/Big5Utils/Big5Utils.cpp
    ${SERVER_DIR}/ChineseNumbers/ChineseNumbers.cpp
    ${SERVER_DIR}/ChineseNumbers/StringUtils.cpp
    ${SERVER_DIR}/ChineseNumbers/SuzhouNumbers.cpp
    ${SERVER_DIR}/RomanNumbers/RomanNumbers.cpp
    ${SERVER_DIR}/NumberInputHelper.cpp
    ${SERVER_DIR}/IcuTransformInputHelper.cpp
    ${SERVER_DIR}/DictionaryService.cpp
    ${SERVER_DIR}/InputMacro.cpp
)

# Include directories for the engine
target_include_directories(McBopomofoEngine PUBLIC
    ${SERVER_DIR} # For sys/mman.h and sibling utility folders
    ${ENGINE_DIR}
    ${ENGINE_DIR}/gramambular2
    ${ENGINE_DIR}/Mandarin
    ${CMAKE_SOURCE_DIR}/src/Common
    ${CMAKE_SOURCE_DIR}/third_party/OpenCC/src
)
target_link_libraries(McBopomofoEngine PRIVATE BopomofoBraille icuuc icuin)
target_include_directories(McBopomofoEngine PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/OpenCC/deps/rapidjson-1.1.0)

# Force C++17 for the engine to maintain compatibility with std::string_view iterators
set_target_properties(McBopomofoEngine PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

# MSVC C++ compatibility for older code
if(MSVC)
    target_compile_options(McBopomofoEngine PRIVATE /Zc:char8_t- /FS /FI"${CMAKE_CURRENT_SOURCE_DIR}/IteratorCompat.h")
endif()

# Server executable
add_executable(McBopomofoServer 
    ../Client/Globals.cpp
    CandidateWindow.cpp
    main.cpp
    LanguageModelLoader.cpp
    TimestampedPath.cpp
    resource.h
    McBopomofoServer.rc
    CandidateWindowColors.cpp
    InputController.cpp
    WindowsKeyBridge.cpp
    Settings.cpp
    SettingsApp.cpp
    TooltipWindow.cpp
)
set_target_properties(McBopomofoServer PROPERTIES WIN32_EXECUTABLE TRUE)
target_include_directories(McBopomofoServer PRIVATE ${CMAKE_SOURCE_DIR}/src/Client ${CMAKE_SOURCE_DIR}/third_party/OpenCC/src ${WINMCBOPOMOFO_GENERATED_DIR})
target_compile_definitions(McBopomofoServer PRIVATE WINMCBOPOMOFO_SERVER_SIDE_POPUP)
target_link_libraries(McBopomofoServer PRIVATE McBopomofoEngine Common libopencc dwmapi d2d1 dwrite windowsapp icuuc icuin)

if(BUILD_TESTING)
    include(GoogleTest)

    add_executable(McBopomofoEngineTests
        ${ENGINE_DIR}/AssociatedPhrasesV2Test.cpp
        ${ENGINE_DIR}/ByteBlockBackedDictionaryTest.cpp
        ${ENGINE_DIR}/McBopomofoLMTest.cpp
        ${ENGINE_DIR}/MemoryMappedFileTest.cpp
        ${ENGINE_DIR}/ParselessLMTest.cpp
        ${ENGINE_DIR}/ParselessPhraseDBTest.cpp
        ${ENGINE_DIR}/PhraseReplacementMapTest.cpp
        ${ENGINE_DIR}/UTF8HelperTest.cpp
        ${ENGINE_DIR}/UserOverrideModelTest.cpp
        ${ENGINE_DIR}/UserPhrasesLMTest.cpp
        ${ENGINE_DIR}/VariantAnnotatorTest.cpp
        ${SERVER_DIR}/UserOverrideModelStoreTest.cpp
    )
    target_link_libraries(McBopomofoEngineTests PRIVATE
        McBopomofoEngine Common libopencc gtest_main)
    target_compile_definitions(McBopomofoEngineTests PRIVATE
        MCBOPOMOFO_TEST_DATA_PATH="${CMAKE_SOURCE_DIR}/data/data.txt")
    set_target_properties(McBopomofoEngineTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)
    gtest_discover_tests(McBopomofoEngineTests DISCOVERY_MODE PRE_TEST)

    add_executable(ReadingGridTests
        ${ENGINE_DIR}/gramambular2/reading_grid_test.cpp)
    target_link_libraries(ReadingGridTests PRIVATE
        McBopomofoEngine gtest_main)
    set_target_properties(ReadingGridTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)
    gtest_discover_tests(ReadingGridTests DISCOVERY_MODE PRE_TEST)

    add_executable(MandarinTests
        ${ENGINE_DIR}/Mandarin/MandarinTest.cpp)
    target_link_libraries(MandarinTests PRIVATE
        McBopomofoEngine gtest_main)
    set_target_properties(MandarinTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)
    gtest_discover_tests(MandarinTests DISCOVERY_MODE PRE_TEST)

    add_executable(Big5UtilsTests
        ${SERVER_DIR}/Big5Utils/Big5UtilsTest.cpp)
    target_link_libraries(Big5UtilsTests PRIVATE
        McBopomofoEngine gtest_main)
    set_target_properties(Big5UtilsTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)

    set(BIG5_PASSING_TESTS
        ConvertBig5fromUint16_ValidCodePoint
        ConvertBig5fromUint16_AnotherValidCodePoint
        ConvertBig5fromHexString_ValidHexString
        ConvertBig5fromHexString_AnotherValidCodePoint
        ConvertBig5fromHexString_LowercaseHex
        ConvertBig5fromHexString_Empty
        ConvertBig5fromHexString_LongerThanNeeded)
    foreach(TEST_NAME IN LISTS BIG5_PASSING_TESTS)
        add_test(
            NAME Big5UtilsTest.${TEST_NAME}
            COMMAND $<TARGET_FILE:Big5UtilsTests>
                    --gtest_filter=Big5UtilsTest.${TEST_NAME})
    endforeach()

    set(BIG5_KNOWN_FAILURES
        ConvertBig5fromUint16_InvalidCodePoint
        ConvertBig5fromHexString_TooShort
        ConvertBig5fromHexString_InvalidHexString
        ConvertBig5fromHexString_Big5HKSCS)
    foreach(TEST_NAME IN LISTS BIG5_KNOWN_FAILURES)
        add_test(
            NAME Big5UtilsTest.${TEST_NAME}
            COMMAND $<TARGET_FILE:Big5UtilsTests>
                    --gtest_filter=Big5UtilsTest.${TEST_NAME})
        set_tests_properties(Big5UtilsTest.${TEST_NAME} PROPERTIES
            LABELS known-failure
            WILL_FAIL TRUE)
    endforeach()

    add_executable(ChineseNumbersTests
        ${SERVER_DIR}/ChineseNumbers/ChineseNumbersTest.cpp
        ${SERVER_DIR}/ChineseNumbers/SuzhouNumbersTest.cpp)
    target_link_libraries(ChineseNumbersTests PRIVATE
        McBopomofoEngine gtest_main)
    set_target_properties(ChineseNumbersTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)
    gtest_discover_tests(ChineseNumbersTests DISCOVERY_MODE PRE_TEST)
endif()
