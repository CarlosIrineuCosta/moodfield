add_library(moodfield-core STATIC
    src/AudioChoice.cpp
    src/ChordWalk.cpp
    src/ControlMap.cpp
    src/CounterMelody.cpp
    src/DronePreview.cpp
    src/EnvConfig.cpp
    src/Fade.cpp
    src/LoopMelody.cpp
    src/MasterStage.cpp
    src/NoteWeaver.cpp
    src/Parts.cpp
    src/RunningLine.cpp
    src/SafetyStage.cpp
    src/StepClock.cpp
    src/TestTone.cpp
    src/ToneMotion.cpp)
target_include_directories(moodfield-core PUBLIC include)
target_compile_features(moodfield-core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(moodfield-core PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(moodfield-core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_executable(core-tests tests/main.cpp)
target_link_libraries(core-tests PRIVATE moodfield-core)
add_test(NAME core-tests COMMAND core-tests)
