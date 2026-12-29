# SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0
cmake_minimum_required(VERSION 3.16)
project(nexora-graph VERSION 0.1.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(NEXORA_BUILD_TESTS "Build selected deterministic regression tests" OFF)
option(NEXORA_BUILD_EXAMPLES "Build the examples" OFF)
option(NEXORA_BUILD_BENCHMARKS "Build benchmarks (not run by default)" OFF)
option(NEXORA_BUILD_RESEARCH "Build historical experimental components and campaigns" OFF)
option(NEXORA_BUILD_LONG_TESTS "Build long-running mutation fuzz campaigns" OFF)

add_library(nexora_graph
  src/graph_intelligence.c
)
add_library(nexora::graph ALIAS nexora_graph)
add_library(graph_intelligence ALIAS nexora_graph)
set_target_properties(nexora_graph PROPERTIES EXPORT_NAME graph INTERFACE_NEXORA_LICENSE "LicenseRef-NEXORA-Evaluation-1.0")
target_include_directories(nexora_graph
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(nexora_graph PUBLIC c_std_11)
if(MSVC)
  target_compile_options(nexora_graph PRIVATE /W4 /WX)
else()
  target_compile_options(nexora_graph PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(NEXORA_BUILD_TESTS)
  include(CTest)
  if(BUILD_TESTING)
    add_executable(nexora_graph_test_test_graph_intelligence tests/test_graph_intelligence.c tests/dense_oracle.c)
    target_link_libraries(nexora_graph_test_test_graph_intelligence PRIVATE nexora_graph)
    if(MSVC)
      target_compile_options(nexora_graph_test_test_graph_intelligence PRIVATE /UNDEBUG /W4 /WX)
    else()
      target_compile_options(nexora_graph_test_test_graph_intelligence PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME nexora_graph_test_graph_intelligence COMMAND nexora_graph_test_test_graph_intelligence)
    add_executable(nexora_graph_test_test_epoch_compare tests/test_epoch_compare.c tests/dense_oracle.c)
    target_link_libraries(nexora_graph_test_test_epoch_compare PRIVATE nexora_graph)
    if(MSVC)
      target_compile_options(nexora_graph_test_test_epoch_compare PRIVATE /UNDEBUG /W4 /WX)
    else()
      target_compile_options(nexora_graph_test_test_epoch_compare PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME nexora_graph_test_epoch_compare COMMAND nexora_graph_test_test_epoch_compare)
    add_executable(nexora_graph_test_test_snapshot tests/test_snapshot.c)
    target_link_libraries(nexora_graph_test_test_snapshot PRIVATE nexora_graph)
    if(MSVC)
      target_compile_options(nexora_graph_test_test_snapshot PRIVATE /UNDEBUG /W4 /WX)
    else()
      target_compile_options(nexora_graph_test_test_snapshot PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME nexora_graph_test_snapshot COMMAND nexora_graph_test_test_snapshot)
    add_executable(nexora_graph_test_test_config_matrix tests/test_config_matrix.c)
    target_link_libraries(nexora_graph_test_test_config_matrix PRIVATE nexora_graph)
    if(MSVC)
      target_compile_options(nexora_graph_test_test_config_matrix PRIVATE /UNDEBUG /W4 /WX)
    else()
      target_compile_options(nexora_graph_test_test_config_matrix PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME nexora_graph_test_config_matrix COMMAND nexora_graph_test_test_config_matrix)
  endif()
endif()

if(NEXORA_BUILD_LONG_TESTS)
  enable_testing()
  add_executable(nexora_graph_test_snapshot_fuzz tests/test_snapshot.c)
  target_compile_definitions(nexora_graph_test_snapshot_fuzz PRIVATE GI_SNAPSHOT_LONG_FUZZ)
  target_link_libraries(nexora_graph_test_snapshot_fuzz PRIVATE nexora_graph)
  if(MSVC)
    target_compile_options(nexora_graph_test_snapshot_fuzz PRIVATE /UNDEBUG /W4 /WX)
  else()
    target_compile_options(nexora_graph_test_snapshot_fuzz PRIVATE -UNDEBUG -Wall -Wextra -Wpedantic -Werror)
  endif()
  add_test(NAME nexora_graph_test_snapshot_fuzz COMMAND nexora_graph_test_snapshot_fuzz)
endif()

if(NEXORA_BUILD_EXAMPLES)
  foreach(example minimal application_fixed_memory)
    add_executable(nexora_graph_example_${example} examples/${example}.c)
    target_link_libraries(nexora_graph_example_${example} PRIVATE nexora_graph)
  endforeach()
  if(NEXORA_BUILD_TESTS AND BUILD_TESTING)
    add_test(NAME nexora_graph_example_minimal COMMAND nexora_graph_example_minimal)
    add_test(NAME nexora_graph_example_application COMMAND nexora_graph_example_application_fixed_memory)
  endif()
endif()

if(NEXORA_BUILD_BENCHMARKS)
  add_executable(nexora_graph_benchmark bench/bench_graph_intelligence.c)
  target_link_libraries(nexora_graph_benchmark PRIVATE nexora_graph)
endif()

if(NEXORA_BUILD_RESEARCH)
  add_executable(nexora_graph_random_campaign tests/random_campaign.c tests/dense_oracle.c)
  add_executable(nexora_graph_statistical_campaign tests/statistical_campaign.c)
  add_executable(nexora_graph_temporal_candidates research/temporal_candidates.c research/test_temporal_candidates.c)
  target_include_directories(nexora_graph_temporal_candidates PRIVATE research)
  add_executable(nexora_graph_phase2_evaluation research/temporal_candidates.c research/phase2_evaluation.c)
  target_include_directories(nexora_graph_phase2_evaluation PRIVATE research)
  target_link_libraries(nexora_graph_phase2_evaluation PRIVATE nexora_graph)
endif()

install(TARGETS nexora_graph
  EXPORT NEXORAgraphTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT NEXORAgraphTargets
  FILE nexora-graphTargets.cmake
  NAMESPACE nexora::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-graph
)
configure_package_config_file(
  cmake/nexora-graphConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-graphConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-graph
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-graphConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(FILES
  LICENSE
  NOTICE
  DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}
)

install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-graphConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/nexora-graphConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/nexora-graph
)
