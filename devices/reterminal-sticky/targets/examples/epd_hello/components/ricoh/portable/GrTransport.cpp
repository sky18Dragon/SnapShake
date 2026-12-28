/*
 * GrTransport: see GrTransport.h. downloadPreview() is GrHttp's (ported from R-Core-2
 * main/gr_api.cpp downloadPhotoPreview) without the socket part; error text unchanged.
 */
#include "GrTransport.h"

#include "GrApiParse.h"

namespace SnapBadge {

bool downloadPreview(GrTransport &http,
                     const CameraPhoto &photo,
                     uint8_t *buffer,
                     size_t capacity,
                     size_t &length) {
  length = 0;
  if (buffer == nullptr || photo.file.empty()) {
    return http.fail("invalid preview request");
  }
  const std::string path =
      "/v1/photos/"
      + GrApi::encodePath(photo.dir.empty() ? photo.file : photo.dir + "/" + photo.file)
      + "?size=" + GrTransport::kPreviewSize;
  if (!http.download(path, GrTransport::kCommandTimeoutMs, buffer, capacity, length)) {
    length = 0;
    return false;
  }
  if (length < 4 || buffer[0] != 0xFF || buffer[1] != 0xD8) {
    length = 0;
    return http.fail("preview truncated or not JPEG");
  }
  return true;
}

}  // namespace SnapBadge
