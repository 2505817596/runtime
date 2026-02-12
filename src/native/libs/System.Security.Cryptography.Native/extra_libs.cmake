
macro(append_extra_cryptography_libs NativeLibsExtra)
    if(CMAKE_STATIC_LIB_LINK)
       set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
    endif(CMAKE_STATIC_LIB_LINK)

    find_package(OpenSSL)
    # This is bad and wrong, but good enough to satisfy the build
    # We only care about having "enough" OpenSSL to get the native lib built
    # here, and it's on the end user to ship libssl/libcrypto from Google
    if(FORCE_ANDROID_OPENSSL AND NOT OPENSSL_FOUND)
        set(OPENSSL_CRYPTO_LIBRARY /usr/lib/x86_64-linux-gnu/libcrypto.so CACHE PATH "libcrypto.so" FORCE)
        set(OPENSSL_SSL_LIBRARY /usr/lib/x86_64-linux-gnu/libssl.so CACHE PATH "libcrypto.so" FORCE)
        # Things get more wrong. We need Desktop OpenSSL headers, but
        # /usr/include is special cased and forbidden. We need to copy
        # the headers to a different location and use them
        if(NOT OPENSSL_INCLUDE_DIR OR NOT EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/ssl.h)
            string(RANDOM LENGTH 24 _s)
            set(OPENSSL_INCLUDE_DIR ${CMAKE_CURRENT_BINARY_DIR}/${_s}/opensslheaders CACHE PATH "temporary directory" FORCE)
            file(MAKE_DIRECTORY ${OPENSSL_INCLUDE_DIR})
            file(COPY /usr/include/openssl DESTINATION ${OPENSSL_INCLUDE_DIR})
            file(GLOB opensslconf
                /usr/include/*-linux-gnu/openssl/*conf*.h
                /usr/include/*-linux-musl/openssl/*conf*.h
                /usr/include/*-uclibc*/openssl/*conf*.h)
            if(opensslconf)
                file(COPY ${opensslconf} DESTINATION ${OPENSSL_INCLUDE_DIR}/openssl/)
            endif()
            if(EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/conf.h)
                file(READ ${OPENSSL_INCLUDE_DIR}/openssl/conf.h _openssl_conf_h)
                if(_openssl_conf_h MATCHES "archs/" AND NOT EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/archs)
                    file(REMOVE ${OPENSSL_INCLUDE_DIR}/openssl/conf.h)
                endif()
            endif()
        endif()
        set(OPENSSL_FOUND TRUE CACHE BOOL "OpenSSL found" FORCE)
    endif()


    if(NOT OPENSSL_FOUND)
        if(FEATURE_DISTRO_AGNOSTIC_SSL AND CLR_CMAKE_TARGET_LINUX_UCLIBC)
            set(_openssl_include_hints)
            if(DEFINED ENV{ROOTFS_DIR})
                list(APPEND _openssl_include_hints "$ENV{ROOTFS_DIR}/usr/include")
            endif()
            if(CMAKE_SYSROOT)
                list(APPEND _openssl_include_hints "${CMAKE_SYSROOT}/usr/include")
            endif()
            list(APPEND _openssl_include_hints /usr/include /usr/local/include)

            if(NOT OPENSSL_INCLUDE_DIR OR NOT EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/ssl.h)
                find_path(OPENSSL_INCLUDE_DIR openssl/ssl.h PATHS ${_openssl_include_hints})
            endif()

            if((NOT OPENSSL_INCLUDE_DIR OR OPENSSL_INCLUDE_DIR STREQUAL "/usr/include") AND EXISTS /usr/include/openssl/ssl.h)
                string(RANDOM LENGTH 24 _s)
                set(OPENSSL_INCLUDE_DIR ${CMAKE_CURRENT_BINARY_DIR}/${_s}/opensslheaders CACHE PATH "temporary directory" FORCE)
                file(MAKE_DIRECTORY ${OPENSSL_INCLUDE_DIR})
                file(COPY /usr/include/openssl DESTINATION ${OPENSSL_INCLUDE_DIR})
                file(GLOB opensslconf
                    /usr/include/*-linux-gnu/openssl/*conf*.h
                    /usr/include/*-linux-musl/openssl/*conf*.h
                    /usr/include/*-uclibc*/openssl/*conf*.h)
                if(opensslconf)
                    file(COPY ${opensslconf} DESTINATION ${OPENSSL_INCLUDE_DIR}/openssl/)
                endif()
                if(EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/conf.h)
                    file(READ ${OPENSSL_INCLUDE_DIR}/openssl/conf.h _openssl_conf_h)
                    if(_openssl_conf_h MATCHES "archs/" AND NOT EXISTS ${OPENSSL_INCLUDE_DIR}/openssl/archs)
                        file(REMOVE ${OPENSSL_INCLUDE_DIR}/openssl/conf.h)
                    endif()
                endif()
            endif()

            if(OPENSSL_INCLUDE_DIR)
                set(OPENSSL_FOUND TRUE)
                set(OPENSSL_CRYPTO_LIBRARY "")
                set(OPENSSL_SSL_LIBRARY "")
                message(WARNING "OpenSSL libraries were not found for linux-uclibc. Continuing with FEATURE_DISTRO_AGNOSTIC_SSL and headers from ${OPENSSL_INCLUDE_DIR}.")
            else()
                message(FATAL_ERROR "!!! Cannot find OpenSSL headers (openssl/ssl.h). Install OpenSSL headers in sysroot or host (e.g. libssl-dev) and retry !!!")
            endif()
        else()
            message(FATAL_ERROR "!!! Cannot find libssl and System.Security.Cryptography.Native cannot build without it. Try installing libssl-dev (on Linux, but this may vary by distro) or openssl (on macOS) !!!. See the requirements document for your specific operating system: https://github.com/dotnet/runtime/tree/main/docs/workflow/requirements.")
        endif()
    endif(NOT OPENSSL_FOUND)


    if (FEATURE_DISTRO_AGNOSTIC_SSL OR CLR_CMAKE_TARGET_OSX OR CLR_CMAKE_TARGET_MACCATALYST)
        # Link with libdl.so to get the dlopen / dlsym / dlclose
        list(APPEND ${NativeLibsExtra} ${CMAKE_DL_LIBS})
    else()
        list(APPEND ${NativeLibsExtra} ${OPENSSL_CRYPTO_LIBRARY} ${OPENSSL_SSL_LIBRARY})
    endif()
endmacro()
