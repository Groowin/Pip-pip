// SPDX-License-Identifier: MIT
// WakeNet alone (no AFE): the app runs it only while nothing plays or records (core/wake_gate.c),
// so there is no echo to cancel, and one synchronous detect() per chunk keeps it in the audio task.
#include "wake.h"

#include "esp_log.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"

static const char *TAG = "wake";

static const esp_wn_iface_t *s_wn;
static model_iface_data_t *s_model;
static int s_chunk;

esp_err_t wake_init(void)
{
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) {
        ESP_LOGW(TAG, "no model partition");
        return ESP_ERR_NOT_FOUND;
    }
    char *name = esp_srmodel_filter(models, ESP_WN_PREFIX, "hijoy");
    if (!name) {
        ESP_LOGW(TAG, "wn9_hijoy_tts not in the model partition");
        return ESP_ERR_NOT_FOUND;
    }
    s_wn = esp_wn_handle_from_name(name);
    s_model = s_wn ? s_wn->create(name, DET_MODE_90) : NULL;
    if (!s_model) {
        ESP_LOGE(TAG, "WakeNet create failed");
        return ESP_FAIL;
    }
    s_chunk = s_wn->get_samp_chunksize(s_model);
    ESP_LOGI(TAG, "%s ready, %d samples per chunk", name, s_chunk);
    return ESP_OK;
}

int wake_chunk_samples(void) { return s_chunk; }

bool wake_detect(int16_t *mono)
{
    return s_model && s_wn->detect(s_model, mono) == WAKENET_DETECTED;
}

void wake_reset(void)
{
    if (s_model) s_wn->clean(s_model);
}
