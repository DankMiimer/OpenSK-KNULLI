# OpenSK-Vita for KNULLI handhelds: its engine, its own renderer (engine/gfx/vita) and its Vita program (engine/app/vita), all
# unchanged, on SceGxm over OpenGL ES and a little SDL. Use ../build_gles.sh.
cmake_minimum_required(VERSION 3.20)
project(OpenSKGles C)
set(OSK "" CACHE PATH "OpenSK-Vita checkout")
set(SYS "" CACHE PATH "headers of EGL, GLES3 and SDL2 in include/, the device's libraries in lib/")
set(CMAKE_C_STANDARD 11)
set(E ${OSK}/engine)
set(H ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(src "")
foreach(m core platform asset world grass anim script quest combat hud game inventory fx magic actor env audio dialogue save chargen swf ui)
  file(GLOB s CONFIGURE_DEPENDS ${E}/${m}/*.c ${E}/${m}/host/*.c)
  list(APPEND src ${s})
endforeach()
file(GLOB s CONFIGURE_DEPENDS ${E}/app/*.c)
list(APPEND src ${s} ${E}/app/vita/main_vita.c ${E}/app/vita/gpu_matrix.c ${OSK}/third_party/shadowforge/sf_core.c)
list(REMOVE_ITEM src ${E}/platform/host/input_host.c ${E}/audio/host/device_host.c)
file(GLOB renderer CONFIGURE_DEPENDS ${E}/gfx/vita/*.c)
set(plain ${E}/gfx/gfx_alloc.c ${E}/gfx/gfx_cpuskin.c ${E}/gfx/gfx_matpool.c)

set(gen ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${gen})
file(GLOB cg CONFIGURE_DEPENDS ${E}/shaders/*.cg ${E}/shaders/*.h)
add_custom_command(OUTPUT ${gen}/kes_programs.c
  COMMAND Python3::Interpreter ${H}/cg2essl.py --upstream ${OSK} --c ${gen}/kes_programs.c
  DEPENDS ${H}/cg2essl.py ${H}/cpp.py ${E}/gfx/gxmcheck/program_table.py ${cg} VERBATIM)
add_custom_target(build_id COMMAND ${CMAKE_COMMAND} -DSRC=${OSK} -DOUT=${gen}/osk_build_id.h -P ${OSK}/cmake/build_id.cmake BYPRODUCTS ${gen}/osk_build_id.h VERBATIM)

add_executable(opensk ${src} ${renderer} ${plain} ${gen}/kes_programs.c ${E}/gfx/gxmcheck/gxc_programs.c
  gxm_gles.c kes_gl.c kes_kernel.c kes_hooks.c kes_input.c kes_audio.c)
add_dependencies(opensk build_id)
target_include_directories(opensk PRIVATE ${E} ${OSK}/shared/include ${E}/gfx/gxmcheck ${gen} ${H} ${E}/quest ${OSK}/third_party)
target_include_directories(opensk SYSTEM PRIVATE ${H}/include ${SYS}/include)
target_compile_definitions(opensk PRIVATE _GNU_SOURCE=1 OSK_VITA=1)
target_compile_options(opensk PRIVATE -O3 -g1 -fno-strict-aliasing -fno-math-errno -ffunction-sections -fdata-sections -Wall -Wno-unused -Wno-missing-braces)
set_property(SOURCE ${src} APPEND PROPERTY COMPILE_OPTIONS -include ${H}/kes_vita.h)
set_property(SOURCE ${renderer} APPEND PROPERTY COMPILE_OPTIONS -include ${H}/kes_hooks.h)
set_property(SOURCE ${E}/gfx/vita/gfx_shadow.c ${E}/gfx/vita/gfx_localmap.c ${E}/gfx/vita/gfx_text.c APPEND PROPERTY COMPILE_DEFINITIONS KES_WATCH_COPIES=1)
set_property(SOURCE ${E}/game/physics.c APPEND PROPERTY COMPILE_OPTIONS -ffast-math)
target_link_options(opensk PRIVATE -Wl,--gc-sections -Wl,--as-needed -L${SYS}/lib -Wl,--allow-shlib-undefined)
target_link_libraries(opensk PRIVATE -l:libmali.so SDL2 pthread m)
