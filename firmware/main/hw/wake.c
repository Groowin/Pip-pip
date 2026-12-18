// SPDX-License-Identifier: MIT
// MultiNet alone (no AFE): the app runs it only while nothing plays or records (core/wake_gate.c),
// so there is no echo to cancel, and one synchronous detect() per chunk keeps it in the audio task.
// The phrases are plain English; MultiNet's own g2p turns them into phonemes when they are added.
#include "wake.h"

#include "esp_log.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "model_path.h"
#include "voice_cmd.h"

static const char *TAG = "voice";

#define LISTEN_WINDOW_MS 6000   /* MultiNet gives up on a phrase after this; we start over */

static const esp_mn_iface_t *s_mn;
static model_iface_data_t *s_model;
static int s_chunk;

static void add_phrases(void)
{
    char text[VCMD_PHRASE_MAX + 1];
    int added = 0;
    for (int i = 0; i < vcmd_phrase_count(); i++) {
        for (int pre = 0; pre < 2; pre++) {
            if (vcmd_phrase_text(i, pre, text, sizeof(text)) <= 0) continue;
            if (esp_mn_commands_add(vcmd_id(i, pre), text) == ESP_OK) added++;
            else ESP_LOGW(TAG, "phrase not added: %s", text);
        }
    }
    esp_mn_error_t *err = esp_mn_commands_update();
    if (err) {
        for (int i = 0; i < err->num; i++) ESP_LOGW(TAG, "phrase rejected: %s", err->phrases[i]->string);
    }
    ESP_LOGI(TAG, "%d phrases", added);
}

esp_err_t wake_init(void)
{
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) {
        ESP_LOGW(TAG, "no model partition");
        return ESP_ERR_NOT_FOUND;
    }
    char *name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH);
    if (!name) {
        ESP_LOGW(TAG, "no English MultiNet in the model partition");
        return ESP_ERR_NOT_FOUND;
    }
    s_mn = esp_mn_handle_from_name(name);
    s_model = s_mn ? s_mn->create(name, LISTEN_WINDOW_MS) : NULL;
    if (!s_model) {
        ESP_LOGE(TAG, "MultiNet create failed");
        return ESP_FAIL;
    }
    esp_mn_commands_alloc(s_mn, s_model);
    add_phrases();
    s_chunk = s_mn->get_samp_chunksize(s_model);
    ESP_LOGI(TAG, "%s ready, %d samples per chunk", name, s_chunk);
    return ESP_OK;
}

int wake_chunk_samples(void) { return s_chunk; }

int wake_detect(int16_t *mono)
{
    if (!s_model) return -1;
    esp_mn_state_t st = s_mn->detect(s_model, mono);
    if (st == ESP_MN_STATE_DETECTING) return -1;
    int id = -1;
    if (st == ESP_MN_STATE_DETECTED) {
        esp_mn_results_t *r = s_mn->get_results(s_model);
        if (r && r->num > 0) id = r->command_id[0];
    }
    s_mn->clean(s_model);   /* detected or timed out: listen for the next phrase */
    return id;
}

void wake_reset(void)
{
    if (s_model) s_mn->clean(s_model);
}
