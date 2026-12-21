file(SHA256 "${HOST}" HASH)
file(WRITE "${OUTPUT}.tmp" "#pragma once\n#define MAOLINK_HOST_DIGEST \"${HASH}\"\n")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
