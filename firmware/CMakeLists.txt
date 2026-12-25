cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The project's name goes in each image (esp_app_desc_t's project_name). That's how each
# firmware knows the other one is in the other app slot, and not some older image
# (components/platform/include/platform/firmware_slot.h has the same names).
if(BAYMUD_TARGET STREQUAL "app")
  project(bay_mud)
elseif(BAYMUD_TARGET STREQUAL "cards")
  project(workshop_cardputer)
elseif(BAYMUD_TARGET STREQUAL "sistra")
  project(sistra_cardputer)
elseif(BAYMUD_TARGET STREQUAL "clack")
  project(clackputer)
else()
  project(baymud_bringup)
endif()
