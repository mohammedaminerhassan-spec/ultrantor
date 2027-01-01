cmake_minimum_required(VERSION 3.16)
project(ultrantor LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ============================================================================
# Ultrantor Mode Switches
# ----------------------------------------------------------------------------
# ULTRANTOR_PERFORMANCE_MODE:
#   OFF (default) -> Eco / Low-RAM mode (minimal RSS like Chttp-web, fast RPS)
#   ON            -> Beast mode (larger pools/buffers, spin-poll, LTO, SIMD)
#
# ULTRANTOR_SECURITY_MODE:
#   OFF (default) -> Lean mode (NO OpenSSL, NO rate-limiter/SipHash/strict
#                    HTTP overhead on the hot path)
#   ON            -> Hardened mode (OpenSSL TLS, strict HTTP/1.1 checks,
#                    SipHash-2-4, TokenBucketLimiter, IpConnLimiter, timeouts)
# ============================================================================
option(ULTRANTOR_PERFORMANCE_MODE "Enable max-performance mode (higher RAM, max RPS & lowest latency)" OFF)
option(ULTRANTOR_SECURITY_MODE "Enable full security hardening + OpenSSL (OFF disables TLS/security hot-path overhead)" OFF)
option(ULTRANTOR_ENABLE_FAST_JSON "Enable vendored yyjson fast zero-malloc JSON wrapper" ON)
option(ULTRANTOR_ENABLE_IO_URING "Enable optional Linux io_uring poller backend" OFF)
option(ULTRANTOR_ENABLE_HTTP2 "Enable HTTP/2 server/client support (requires libnghttp2)" OFF)
option(ULTRANTOR_ENABLE_HTTP3 "Enable HTTP/3 server/client support" OFF)
option(ULTRANTOR_ENABLE_ARGON2 "Argon2id password storage (libsodium)" ON)
option(ULTRANTOR_ENABLE_SSH "SSH client with known-host verification (libssh)" ON)
option(ULTRANTOR_BUILD_TESTS "Run Ultrantor integration tests" OFF)
if(ULTRANTOR_ENABLE_HTTP3 AND NOT ULTRANTOR_SECURITY_MODE)
    message(FATAL_ERROR "HTTP/3 requires TLS 1.3. Enable SECURITY_MODE or disable HTTP3.")
endif()
option(ULTRANTOR_ENABLE_LTO "Enable Link-Time Optimization in Release builds (forced ON in performance mode)" OFF)
option(ULTRANTOR_NATIVE_ARCH "Tune for host CPU (x86-64-v3 + mtune=native / arm64 native)" ON)
option(ULTRANTOR_MINIMAL_RAM "Minimize binary size & idle RSS (-fno-asynchronous-unwind-tables, strip sections)" OFF)

find_package(Threads REQUIRED)

# Optional fast JSON (yyjson)
if(ULTRANTOR_ENABLE_FAST_JSON AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson/yyjson.c")
    add_library(ultrantor_yyjson STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson/yyjson.c"
    )
    target_include_directories(ultrantor_yyjson PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson"
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ultrantor_yyjson PRIVATE -O3 $<$<CONFIG:Release>:-ffunction-sections -fdata-sections>)
    endif()
endif()

# Core sources
set(ULTRANTOR_SOURCES
    utils/AsyncFileLogger.cc
    utils/ConcurrentTaskQueue.cc
    utils/Date.cc
    utils/Logger.cc
    utils/LogStream.cc
    utils/MsgBuffer.cc
    utils/SerialTaskQueue.cc
    utils/TimingWheel.cc
    utils/Utilities.cc
    net/Channel.cc
    net/EventLoop.cc
    net/EventLoopThread.cc
    net/EventLoopThreadPool.cc
    net/InetAddress.cc
    net/TcpClient.cc
    net/TcpConnection.cc
    net/TcpServer.cc
    net/inner/Acceptor.cc
    net/inner/AsyncStreamBufferNode.cc
    net/inner/Connector.cc
    net/inner/FileBufferNodeUnix.cc
    net/inner/MemBufferNode.cc
    net/inner/NormalResolver.cc
    net/inner/Poller.cc
    net/inner/Socket.cc
    net/inner/StreamBufferNode.cc
    net/inner/TcpConnectionImpl.cc
    net/inner/Timer.cc
    net/inner/TimerQueue.cc
    net/inner/poller/EpollPoller.cc
    net/inner/poller/KqueuePoller.cc
    net/inner/poller/PollPoller.cc
    http/HttpClient.cc
    http/HttpParser.cc
    http/HttpServer.cc
    websocket/WebSocketCodec.cc
)

if(ULTRANTOR_ENABLE_IO_URING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND ULTRANTOR_SOURCES net/inner/poller/IoUringPoller.cc)
endif()

if(ULTRANTOR_ENABLE_HTTP2)
    list(APPEND ULTRANTOR_SOURCES http2/Http2Client.cc http2/Http2Server.cc)
endif()

if(ULTRANTOR_ENABLE_HTTP3)
    list(APPEND ULTRANTOR_SOURCES http3/Http3Client.cc http3/Http3Server.cc)
endif()

# Security & OpenSSL ONLY when ULTRANTOR_SECURITY_MODE is ON
if(ULTRANTOR_SECURITY_MODE)
    find_package(OpenSSL REQUIRED)
    list(APPEND ULTRANTOR_SOURCES
        net/inner/tlsprovider/OpenSSLProvider.cc
        utils/crypto/openssl.cc
        utils/crypto/md5.cc
        utils/crypto/sha1.cc
        utils/crypto/sha256.cc
        utils/crypto/blake3.cc
    )
else()
    # Lightweight bundled hash fallbacks (zero OpenSSL dependency) used by Utilities.cc
    list(APPEND ULTRANTOR_SOURCES
        utils/crypto/md5.cc
        utils/crypto/sha1.cc
        utils/crypto/sha256.cc
        utils/crypto/sha3.cc
        utils/crypto/blake2.cc
    )
endif()

add_library(ultrantor STATIC ${ULTRANTOR_SOURCES})
add_library(ultrantor::ultrantor ALIAS ultrantor)

# Ensure <ultrantor/...> includes always resolve even when the checkout
# directory has a different name than "ultrantor".
set(ULTRANTOR_INCLUDE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
get_filename_component(_ULTRANTOR_DIR_NAME "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
if(NOT _ULTRANTOR_DIR_NAME STREQUAL "ultrantor")
    set(ULTRANTOR_INCLUDE_ROOT "${CMAKE_BINARY_DIR}/_ultrantor_inc")
    file(MAKE_DIRECTORY "${ULTRANTOR_INCLUDE_ROOT}")
    file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}" "${ULTRANTOR_INCLUDE_ROOT}/ultrantor" SYMBOLIC)
endif()

target_include_directories(ultrantor
    PUBLIC
        "${ULTRANTOR_INCLUDE_ROOT}"
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/utils"
        "${CMAKE_CURRENT_SOURCE_DIR}/net"
        "${CMAKE_CURRENT_SOURCE_DIR}/net/inner"
        "${CMAKE_CURRENT_SOURCE_DIR}/net/inner/poller"
        "${CMAKE_CURRENT_SOURCE_DIR}/net/inner/tlsprovider"
        "${CMAKE_CURRENT_SOURCE_DIR}/http"
        "${CMAKE_CURRENT_SOURCE_DIR}/websocket"
)

target_compile_definitions(ultrantor PUBLIC
    ULTRANTOR_STATIC_DEFINE=1
    ULTRANTOR_PERFORMANCE_MODE=$<BOOL:${ULTRANTOR_PERFORMANCE_MODE}>
    ULTRANTOR_SECURITY_MODE=$<BOOL:${ULTRANTOR_SECURITY_MODE}>
    ULTRANTOR_ENABLE_FAST_JSON=$<BOOL:${ULTRANTOR_ENABLE_FAST_JSON}>
)

if(ULTRANTOR_ENABLE_IO_URING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBURING REQUIRED liburing)
    target_compile_definitions(ultrantor PUBLIC ULTRANTOR_USE_IO_URING=1)
    target_include_directories(ultrantor PUBLIC ${LIBURING_INCLUDE_DIRS})
    target_link_libraries(ultrantor PUBLIC ${LIBURING_LIBRARIES})
endif()

if(ULTRANTOR_ENABLE_HTTP2 OR ULTRANTOR_ENABLE_HTTP3 OR
   (ULTRANTOR_SECURITY_MODE AND (ULTRANTOR_ENABLE_ARGON2 OR ULTRANTOR_ENABLE_SSH)))
    find_package(PkgConfig REQUIRED)
endif()
if(ULTRANTOR_ENABLE_HTTP2)
    pkg_check_modules(NGHTTP2 REQUIRED IMPORTED_TARGET libnghttp2)
    target_compile_definitions(ultrantor PUBLIC USE_HTTP2=1)
    target_link_libraries(ultrantor PUBLIC PkgConfig::NGHTTP2)
endif()

if(ULTRANTOR_ENABLE_HTTP3)
    pkg_check_modules(QUIC REQUIRED IMPORTED_TARGET
        libngtcp2_crypto_gnutls libngtcp2 libnghttp3 gnutls)
    target_compile_definitions(ultrantor PUBLIC USE_HTTP3=1)
    target_link_libraries(ultrantor PUBLIC PkgConfig::QUIC)
endif()

if(ULTRANTOR_SECURITY_MODE)
    if(ULTRANTOR_ENABLE_ARGON2)
        pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium>=1.0.15)
        target_compile_definitions(ultrantor PUBLIC ULTRANTOR_HAS_ARGON2=1)
        target_link_libraries(ultrantor PUBLIC PkgConfig::SODIUM)
    endif()
    if(ULTRANTOR_ENABLE_SSH)
        pkg_check_modules(SSH REQUIRED IMPORTED_TARGET libssh>=0.9)
        target_compile_definitions(ultrantor PUBLIC ULTRANTOR_HAS_SSH=1)
        target_link_libraries(ultrantor PUBLIC PkgConfig::SSH)
    endif()
    target_compile_definitions(ultrantor PUBLIC USE_OPENSSL=1)
    target_link_libraries(ultrantor PUBLIC OpenSSL::SSL OpenSSL::Crypto)
endif()

if(TARGET ultrantor_yyjson)
    target_link_libraries(ultrantor PUBLIC ultrantor_yyjson)
endif()

target_link_libraries(ultrantor PUBLIC Threads::Threads)

# Compiler optimization flags
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(ULTRANTOR_OPT_FLAGS -O3 -ffunction-sections -fdata-sections)
    if(ULTRANTOR_NATIVE_ARCH)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64|i[3-6]86")
            list(APPEND ULTRANTOR_OPT_FLAGS -march=x86-64-v3 -mtune=native)
        else()
            list(APPEND ULTRANTOR_OPT_FLAGS -march=native)
        endif()
    endif()
    if(ULTRANTOR_PERFORMANCE_MODE)
        list(APPEND ULTRANTOR_OPT_FLAGS -fomit-frame-pointer)
    endif()
    if(ULTRANTOR_MINIMAL_RAM)
        list(APPEND ULTRANTOR_OPT_FLAGS -fno-asynchronous-unwind-tables -fno-ident)
    endif()
    target_compile_options(ultrantor PRIVATE $<$<CONFIG:Release>:${ULTRANTOR_OPT_FLAGS}>)
endif()

# LTO (forced ON in performance mode or when explicitly requested)
if(ULTRANTOR_PERFORMANCE_MODE OR ULTRANTOR_ENABLE_LTO)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(ultrantor PUBLIC $<$<CONFIG:Release>:-flto=auto>)
        target_link_options(ultrantor PUBLIC $<$<CONFIG:Release>:-flto=auto>)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(ultrantor PUBLIC $<$<CONFIG:Release>:-flto>)
        target_link_options(ultrantor PUBLIC $<$<CONFIG:Release>:-flto>)
    endif()
endif()

if(ULTRANTOR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
