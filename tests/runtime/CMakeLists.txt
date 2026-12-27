find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME runtime_critical_section_generation COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/test_critical_sections.py
  ${CMAKE_SOURCE_DIR}/shims/kernel32/sync.cpp ${CMAKE_CXX_COMPILER} "${CMAKE_OSX_SYSROOT}")
add_executable(runtime_dispatch_cache test_dispatch_cache.cpp ${CMAKE_SOURCE_DIR}/runtime/src/dispatch.cpp)
target_compile_definitions(runtime_dispatch_cache PRIVATE DIRT2_TEST_DIRECT_THUNKS=1 __SWITCH__=1)
target_include_directories(runtime_dispatch_cache PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
target_link_libraries(runtime_dispatch_cache PRIVATE Threads::Threads)
add_test(NAME runtime_dispatch_cache COMMAND runtime_dispatch_cache)
add_library(memory_baseline OBJECT memory_variant.c)
add_library(memory_inline OBJECT memory_variant.c)
foreach(target memory_baseline memory_inline)
  target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
  target_compile_definitions(${target} PRIVATE RECOMP_TSO=1)
  target_compile_options(${target} PRIVATE -O2)
endforeach()
target_compile_definitions(memory_inline PRIVATE RECOMP_INLINE_GUEST_MEMORY=1 RECOMP_ALIGNED_WINDOW=1 VARIANT=inline_memory)
add_executable(runtime_memory_inline test_memory_inline.cpp $<TARGET_OBJECTS:memory_baseline> $<TARGET_OBJECTS:memory_inline>)
add_test(NAME runtime_memory_inline COMMAND runtime_memory_inline)

add_executable(runtime_pc_sampling test_pc_sampling.cpp)
target_include_directories(runtime_pc_sampling PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
add_test(NAME runtime_pc_sampling COMMAND runtime_pc_sampling)

# Assertions are the regression checks, including release test builds.
foreach(target runtime_dispatch_cache runtime_memory_inline runtime_pc_sampling)
  target_compile_options(${target} PRIVATE -UNDEBUG)
endforeach()

# Compare the experimental scheduler against the game's existing parallel map.
if(EXISTS "${DIRT2_GAME_DIR}/system/workerMap8Core.xml")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_executable(switch_stock_worker_map ../switch/test_stock_worker_map.cpp)
  target_include_directories(switch_stock_worker_map PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/runtime/include)
  target_compile_options(switch_stock_worker_map PRIVATE -UNDEBUG)
  add_test(NAME switch_stock_worker_map COMMAND switch_stock_worker_map "${DIRT2_GAME_DIR}/system/workerMap8Core.xml")
  add_executable(switch_worker_topology ../switch/test_worker_topology.cpp)
  target_include_directories(switch_worker_topology PRIVATE ${CMAKE_SOURCE_DIR})
  add_test(NAME switch_worker_topology COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_SOURCE_DIR}/tests/switch/test_worker_topology.py $<TARGET_FILE:switch_worker_topology>
    "${DIRT2_GAME_DIR}/system/workerMap8Core.xml")
endif()

add_executable(d3d11_shadow_write ../d3d11/test_shadow_write.cpp)
target_include_directories(d3d11_shadow_write PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_options(d3d11_shadow_write PRIVATE -UNDEBUG)
add_test(NAME d3d11_shadow_write COMMAND d3d11_shadow_write)
add_executable(d3d11_upload_worker ../d3d11/test_upload_worker.cpp)
target_include_directories(d3d11_upload_worker PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(d3d11_upload_worker PRIVATE __SWITCH2__=1)
target_compile_options(d3d11_upload_worker PRIVATE -UNDEBUG)
target_link_libraries(d3d11_upload_worker PRIVATE Threads::Threads)
add_test(NAME d3d11_upload_worker COMMAND d3d11_upload_worker)
set_tests_properties(d3d11_upload_worker PROPERTIES TIMEOUT 30)

add_executable(runtime_owned_guest_window test_owned_guest_window.cpp)
target_include_directories(runtime_owned_guest_window PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
target_compile_options(runtime_owned_guest_window PRIVATE -UNDEBUG)
add_test(NAME runtime_owned_guest_window COMMAND runtime_owned_guest_window)

add_executable(runtime_native_stack_walk test_native_stack_walk.cpp)
target_include_directories(runtime_native_stack_walk PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
target_compile_options(runtime_native_stack_walk PRIVATE -UNDEBUG)
add_test(NAME runtime_native_stack_walk COMMAND runtime_native_stack_walk)

add_test(NAME runtime_waits COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/test_waits.py
  ${CMAKE_SOURCE_DIR}/shims/kernel32/sync.cpp ${CMAKE_CXX_COMPILER} "${CMAKE_OSX_SYSROOT}")
foreach(target IN ITEMS proxy_lookup_cache pointer_array)
  add_executable(${target} ../com/test_${target}.cpp)
  target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR})
  target_compile_options(${target} PRIVATE -UNDEBUG)
  add_test(NAME ${target} COMMAND ${target})
endforeach()

add_test(NAME runtime_switch_exit COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/test_switch_exit.py
  ${CMAKE_SOURCE_DIR}/platform/sdl/sdl_main.cpp ${CMAKE_CXX_COMPILER} "${CMAKE_OSX_SYSROOT}")
add_test(NAME runtime_handle_cache COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/test_handle_cache.py
  ${CMAKE_SOURCE_DIR}/shims/core.cpp ${CMAKE_CXX_COMPILER} "${CMAKE_OSX_SYSROOT}")
target_compile_definitions(d3d11_shadow_write PRIVATE __SWITCH2__=1)

add_executable(runtime_profile_buffer test_profile_buffer.cpp)
target_include_directories(runtime_profile_buffer PRIVATE ${CMAKE_SOURCE_DIR}/runtime/include)
target_link_libraries(runtime_profile_buffer PRIVATE Threads::Threads)
target_compile_options(runtime_profile_buffer PRIVATE -UNDEBUG)
add_test(NAME runtime_profile_buffer COMMAND runtime_profile_buffer)
set_tests_properties(runtime_profile_buffer PROPERTIES TIMEOUT 15)
add_test(NAME runtime_switch_registers COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/test_switch_registers.py ${CMAKE_C_COMPILER} "${CMAKE_OSX_SYSROOT}")
