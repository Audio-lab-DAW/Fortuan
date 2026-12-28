# the LV2 bundle of the plug-in checks (lv2test.cpp); build it by name: ninja al-lv2-test
set(AL_LV2_TEST "${CMAKE_BINARY_DIR}/LV2/Fortuan Test.lv2")
add_library(al-lv2-test MODULE EXCLUDE_FROM_ALL lv2test.cpp)
target_include_directories(al-lv2-test PRIVATE ../../third_party/lv2)
set_target_properties(al-lv2-test PROPERTIES PREFIX "" OUTPUT_NAME "test" SUFFIX ".so" CXX_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY ${AL_LV2_TEST})
foreach(f manifest.ttl test.ttl)
  add_custom_command(TARGET al-lv2-test POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/${f}" "${AL_LV2_TEST}/${f}" VERBATIM)
endforeach()
