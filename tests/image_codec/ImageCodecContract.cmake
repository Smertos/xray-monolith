set(vendor_license_path "${XRAY_REPOSITORY_ROOT}/src/3rd party/stb/LICENSE")
if(NOT EXISTS "${vendor_license_path}")
    message(FATAL_ERROR "Vendored stb LICENSE is missing")
endif()

file(READ "${XRAY_REPOSITORY_ROOT}/src/xrImageCodec/ImageCodec.h" public_header)
file(READ "${XRAY_REPOSITORY_ROOT}/src/3rd party/stb/README.xray.md" provenance)
file(READ "${vendor_license_path}" vendor_license)
file(SHA256 "${XRAY_REPOSITORY_ROOT}/src/3rd party/stb/stb_image_write.h" vendor_sha256)
file(SHA256 "${vendor_license_path}" license_sha256)

set(forbidden_public_tokens
    "xrCore" "xrEngine" "SDL_" "stbi_" "ID3D" "VkInstance" "VkDevice"
    "LocatorAPI" "IReader" "IWriter" "FS." "string_path" "shared_str"
)
foreach(token IN LISTS forbidden_public_tokens)
    string(FIND "${public_header}" "${token}" token_offset)
    if(NOT token_offset EQUAL -1)
        message(FATAL_ERROR "ImageCodec.h exposes forbidden engine/platform token: ${token}")
    endif()
endforeach()

set(expected_sha256 "cbd5f0ad7a9cf4468affb36354a1d2338034f2c12473cf1a8e32053cb6914a05")
if(NOT vendor_sha256 STREQUAL expected_sha256)
    message(FATAL_ERROR "Vendored stb_image_write.h SHA-256 changed: ${vendor_sha256}")
endif()
set(expected_license_sha256 "1f7c25a96c35b1353921102bf0f6c8b24b9bbebc1b4d97a2a2912a8473238e17")
if(NOT license_sha256 STREQUAL expected_license_sha256)
    message(FATAL_ERROR "Vendored stb LICENSE SHA-256 changed: ${license_sha256}")
endif()
foreach(license_text IN ITEMS
    "MIT License"
    "Copyright (c) 2017 Sean Barrett"
    "Permission is hereby granted, free of charge"
    "THE SOFTWARE IS PROVIDED \"AS IS\""
)
    string(FIND "${vendor_license}" "${license_text}" license_offset)
    if(license_offset EQUAL -1)
        message(FATAL_ERROR "Vendored stb LICENSE lacks expected MIT text: ${license_text}")
    endif()
endforeach()

foreach(provenance_line IN ITEMS
    "Version: stb_image_write v1.16"
    "Commit: `31c1ad37456438565541f4919958214b6e762fb4`"
    "SHA-256: `${expected_sha256}`"
    "License selection: MIT"
)
    string(FIND "${provenance}" "${provenance_line}" line_offset)
    if(line_offset EQUAL -1)
        message(FATAL_ERROR "Missing stb provenance field: ${provenance_line}")
    endif()
endforeach()
