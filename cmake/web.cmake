# WebAssembly (Emscripten): included right after project(), before SDL, so every object gets the thread flags.
if(EMSCRIPTEN_VERSION VERSION_LESS 6.0.12)
  message(FATAL_ERROR "The web build needs Emscripten 6.0.12 or later (tools/web/setup.sh installs it).")
endif()

option(NUWORLD_WEB_SIMD "Compile with WebAssembly SIMD (128 bit)" ON)

# The game's own main, the vblank clock and the EE threads block: real threads, and longjmp out of an EE thread.
add_compile_options(-pthread -sSUPPORT_LONGJMP=wasm)
add_link_options(-pthread -sSUPPORT_LONGJMP=wasm)
if(NUWORLD_WEB_SIMD)
  add_compile_options(-msimd128)
endif()
set(SDL_PTHREADS ON CACHE BOOL "" FORCE)
set(CMAKE_EXECUTABLE_SUFFIX .js)

# The host view libclang gives the generators.
set(NW_HOST_TARGET wasm32-unknown-emscripten)

set(nw_web_link
  -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB
  -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=192MB -sMAXIMUM_MEMORY=2GB
  -sPROXY_TO_PTHREAD -sEXIT_RUNTIME
  --js-library ${CMAKE_CURRENT_SOURCE_DIR}/src/web/library_nuworld.js
  -Wno-pthreads-mem-growth)

# A C test: runs in Node on the machine's own files.
function(nw_web_test target)
  target_link_options(${target} PRIVATE ${nw_web_link} -sENVIRONMENT=node,worker -sNODERAWFS -sASSERTIONS -O1 --profiling-funcs)
endfunction()

function(nw_web_targets)
  target_sources(crashwoc-nuworld PRIVATE src/web/glcache.c src/web/touch.c src/web/web.c)
  if(TARGET nuworld_test_pad)
    target_sources(nuworld_test_pad PRIVATE src/web/touch.c)
  endif()
  get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  list(FILTER targets INCLUDE REGEX "^nuworld_test_")
  foreach(target IN LISTS targets)
    nw_web_test(${target})
  endforeach()
  nw_web_app(crashwoc-nuworld)
  if(NUWORLD_TESTS AND NUWORLD_DECOMP)
    nw_web_headless()
  endif()
endfunction()

# The game's own command line in Node (--stepped, --check-data, --dump...), for the checks on game data. No drawing.
function(nw_web_headless)
  add_executable(nuworld-headless web/tests/headless.c $<TARGET_OBJECTS:crashwoc-nuworld>)
  get_target_property(libs crashwoc-nuworld LINK_LIBRARIES)
  target_link_libraries(nuworld-headless PRIVATE ${libs})
  nw_web_test(nuworld-headless)
  target_link_options(nuworld-headless PRIVATE -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2
    --pre-js ${CMAKE_CURRENT_SOURCE_DIR}/web/tests/headless-pre.js)
  file(CONFIGURE OUTPUT nuworld-headless CONTENT
    "#!/bin/sh\nexec \"${CMAKE_CROSSCOMPILING_EMULATOR}\" \"${CMAKE_CURRENT_BINARY_DIR}/nuworld-headless.js\" \"$@\"\n" @ONLY)
  file(CHMOD ${CMAKE_CURRENT_BINARY_DIR}/nuworld-headless
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endfunction()

function(nw_web_app target)
  target_link_options(${target} PRIVATE ${nw_web_link} -sWASMFS
    -sFORCE_FILESYSTEM # SDL's drop handlers use FS
    -sENVIRONMENT=web,worker -sMODULARIZE -sEXPORT_ES6 -sEXPORT_NAME=createNuWorld
    -sPTHREAD_POOL_SIZE=8
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sOFFSCREENCANVAS_SUPPORT
    # SDL sets Module.requestFullscreen, which assertions make read-only unless it is exported.
    $<$<CONFIG:Debug>:-sASSERTIONS -sGL_ASSERTIONS -sEXPORTED_RUNTIME_METHODS=requestFullscreen>
    $<$<NOT:$<CONFIG:Debug>>:-sGL_TRACK_ERRORS=0>)
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/web/library_nuworld.js)
  # The folder to put on a web server.
  set(web ${CMAKE_CURRENT_BINARY_DIR}/web)
  file(GLOB page CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/web/*)
  add_custom_command(OUTPUT ${web}/sw.js
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/web/dist.py --build ${CMAKE_CURRENT_BINARY_DIR}
      --out ${web} --version ${PROJECT_VERSION} --emscripten ${EMSCRIPTEN_ROOT_PATH}
    DEPENDS ${target} ${page} ${CMAKE_CURRENT_SOURCE_DIR}/tools/web/dist.py
      ${CMAKE_CURRENT_SOURCE_DIR}/tools/package.py VERBATIM)
  add_custom_target(nuworld_web ALL DEPENDS ${web}/sw.js)
endfunction()
