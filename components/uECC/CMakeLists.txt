idf_component_register(
    SRCS "uECC.c"
    INCLUDE_DIRS "."
    REQUIRES esp_system
)

# Only compile P-224 support to minimise flash usage
target_compile_definitions(${COMPONENT_LIB} PUBLIC
    uECC_SUPPORTS_secp160r1=0
    uECC_SUPPORTS_secp192r1=0
    uECC_SUPPORTS_secp224r1=1
    uECC_SUPPORTS_secp256r1=0
    uECC_SUPPORTS_secp256k1=0
    uECC_SQUARE_FUNC=0
    uECC_OPTIMIZATION_LEVEL=2
    uECC_ENABLE_VLI_API=0
)
