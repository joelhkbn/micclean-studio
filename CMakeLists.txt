cmake_minimum_required(VERSION 3.20)
project(MicClean VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8 /MP /permissive-)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

set(RNNOISE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/rnnoise)
add_library(rnnoise STATIC
  ${RNNOISE_DIR}/src/denoise.c
  ${RNNOISE_DIR}/src/rnn.c
  ${RNNOISE_DIR}/src/pitch.c
  ${RNNOISE_DIR}/src/kiss_fft.c
  ${RNNOISE_DIR}/src/celt_lpc.c
  ${RNNOISE_DIR}/src/nnet.c
  ${RNNOISE_DIR}/src/nnet_default.c
  ${RNNOISE_DIR}/src/parse_lpcnet_weights.c
  ${RNNOISE_DIR}/src/rnnoise_data.c
  ${RNNOISE_DIR}/src/rnnoise_tables.c
)
target_include_directories(rnnoise PUBLIC ${RNNOISE_DIR}/include PRIVATE ${RNNOISE_DIR}/src)
if(MSVC)
  target_compile_options(rnnoise PRIVATE /W0)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86|X86|i.86)$")
    target_compile_definitions(rnnoise PRIVATE OPUS_X86_MAY_HAVE_SSE2)
  endif()
endif()

set(MICCLEAN_SOURCES
  src/main.cpp
  src/dsp/fft.cpp
  src/dsp/spectrum.cpp
  src/dsp/rnnoise_wrap.cpp
  src/dsp/spectral_denoise.cpp
  src/dsp/deesser.cpp
  src/dsp/saturator.cpp
  src/dsp/gate.cpp
  src/dsp/compressor.cpp
  src/dsp/resampler.cpp
  src/dsp/filter_chain.cpp
  src/io/wav.cpp
  src/audio/wasapi_io.cpp
  src/app/presets.cpp
  src/app/offline.cpp
  src/app/console.cpp
  src/app/selftest.cpp
  src/app/engine.cpp
  src/ui/gui.cpp
)

add_executable(MicClean WIN32 ${MICCLEAN_SOURCES})
target_include_directories(MicClean PRIVATE src)
target_link_libraries(MicClean PRIVATE
  rnnoise
  ole32 oleaut32 uuid propsys
  gdiplus dwmapi
  user32 gdi32 shell32 comctl32 shlwapi advapi32
)
if(MSVC)
  target_compile_options(MicClean PRIVATE /W3)
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(MICCLEAN_OUTPUT_NAME MicClean-x86)
  message(STATUS "MicClean: building 32-bit (x86) -> dist/MicClean-x86.exe")
else()
  set(MICCLEAN_OUTPUT_NAME MicClean)
  message(STATUS "MicClean: building 64-bit (x64) -> dist/MicClean.exe")
endif()

set_target_properties(MicClean PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/dist
  RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_CURRENT_SOURCE_DIR}/dist
  RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_CURRENT_SOURCE_DIR}/dist
  OUTPUT_NAME ${MICCLEAN_OUTPUT_NAME}
)
