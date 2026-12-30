# the effect that misbehaves (badtest.cpp); build it by name: ninja al-bad-test
add_library(al-bad-test MODULE EXCLUDE_FROM_ALL badtest.cpp)
if(APPLE)
  target_sources(al-bad-test PRIVATE badtest_mac.mm)
  set_source_files_properties(badtest_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
  target_link_libraries(al-bad-test PRIVATE "-framework Cocoa" "-framework QuartzCore")
elseif(WIN32)
  target_link_libraries(al-bad-test PRIVATE user32)
endif()
set_target_properties(al-bad-test PROPERTIES PREFIX "" OUTPUT_NAME "Fortuan Trouble" SUFFIX ".clap" CXX_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/BAD)
