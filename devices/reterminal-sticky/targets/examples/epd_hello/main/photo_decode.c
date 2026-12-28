#include "photo_decode.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"

static const char *TAG = "photo";

#define DECODED_BYTES (SNAP_PHOTO_PIXELS * 2)  /* CbYCrY, 2 bytes per pixel */

static uint8_t *s_decoded;
static uint8_t *s_photo;

/* Decode to CbYCrY and keep the Y bytes: no colour conversion is needed. */
static esp_err_t decode_luma(const uint8_t *jpeg, size_t length, int *width, int *height)
{
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type = JPEG_PIXEL_FORMAT_CbYCrY;
    jpeg_dec_handle_t decoder;
    ESP_RETURN_ON_FALSE(jpeg_dec_open(&config, &decoder) == JPEG_ERR_OK, ESP_ERR_NO_MEM, TAG, "decoder");

    esp_err_t ret = ESP_OK;
    jpeg_dec_io_t io = {.inbuf = (uint8_t *)jpeg, .inbuf_len = (int)length, .outbuf = s_decoded};
    jpeg_dec_header_info_t info;
    int needed = 0;
    ESP_GOTO_ON_FALSE(jpeg_dec_parse_header(decoder, &io, &info) == JPEG_ERR_OK &&
                          jpeg_dec_get_outbuf_len(decoder, &needed) == JPEG_ERR_OK,
                      ESP_ERR_INVALID_RESPONSE, done, TAG, "bad JPEG header");
    ESP_GOTO_ON_FALSE(info.width <= SNAP_PHOTO_LONG && info.height <= SNAP_PHOTO_LONG &&
                          needed == info.width * info.height * 2 && needed <= DECODED_BYTES, ESP_ERR_INVALID_SIZE, done,
                      TAG, "unexpected size %ux%u", info.width, info.height);
    ESP_GOTO_ON_FALSE(jpeg_dec_process(decoder, &io) == JPEG_ERR_OK, ESP_ERR_INVALID_RESPONSE, done, TAG,
                      "damaged JPEG");
    *width = info.width;
    *height = info.height;
    for (int i = 0; i < info.width * info.height; i++) s_decoded[i] = s_decoded[2 * i + 1];
done:
    jpeg_dec_close(decoder);
    return ret;
}

esp_err_t photo_decode(const uint8_t *jpeg, size_t length, const snap_metadata_t *meta, snap_image_t *out)
{
    if (!s_decoded) s_decoded = heap_caps_aligned_alloc(16, DECODED_BYTES, MALLOC_CAP_SPIRAM);
    if (!s_photo) s_photo = heap_caps_malloc(SNAP_PHOTO_PIXELS, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(s_decoded && s_photo, ESP_ERR_NO_MEM, TAG, "buffers");

    int width = 0, height = 0;
    ESP_RETURN_ON_ERROR(decode_luma(jpeg, length, &width, &height), TAG, "decode");
    ESP_LOGI(TAG, "%dx%d, %u bytes, orientation %d", width, height, (unsigned)length, meta->orientation);
    ESP_RETURN_ON_FALSE(snap_fit_photo(s_decoded, width, height, meta, s_photo, out), ESP_ERR_INVALID_SIZE,
                        TAG, "does not fit");
    return ESP_OK;
}
