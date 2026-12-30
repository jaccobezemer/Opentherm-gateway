// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ota_server.h"
#include "ot_gateway.h"
#include "ot_log.h"
#include "ot_proto.h"
#include "ot_state.h"
#include "settings.h"
#include "wifi_manager.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "ota_server";
static httpd_handle_t s_server = NULL;

#define FAVICON_LINK "<link rel='icon' type='image/svg+xml' href='/favicon.svg'>"

#define WS_MAX_CLIENTS 4
static int s_ws_fds[WS_MAX_CLIENTS];
static int s_ws_count = 0;

/* ── Gedeelde CSS ─────────────────────────────────────────────────────── */

#define PAGE_CSS \
    "body{font-family:sans-serif;background:#1a1a2e;color:#ccc;margin:0;padding:12px}" \
    "h1{color:#00aa44;margin-bottom:4px;font-size:22px}" \
    ".meta{color:#666;font-size:13px;margin-bottom:14px}" \
    ".links a{color:#00aa44;text-decoration:none;margin-right:18px;font-size:14px}" \
    ".back{color:#00aa44;text-decoration:none;margin-bottom:12px;display:inline-block}" \
    ".box{background:#222233;border-radius:10px;padding:16px;margin-bottom:14px;max-width:640px}" \
    "h2{color:#aaa;font-size:13px;margin:0 0 12px;text-transform:uppercase;letter-spacing:.05em}" \
    "button{padding:12px 22px;background:#00aa44;color:#fff;border:none;border-radius:8px;" \
    "font-size:15px;cursor:pointer}button:disabled{background:#555}" \
    ".ok{color:#00aa44}.err{color:#c22}.warn{color:#ff8800}"

/* ── Statusgegevens als JSON ──────────────────────────────────────────── */

static void add_f88(cJSON *o, const char *key, uint8_t id)
{
    float v;
    if (ot_state_get_float(id, &v, NULL)) {
        cJSON_AddNumberToObject(o, key, roundf(v * 100.0f) / 100.0f);
    }
}

// Een oud debiet is misleidend: de kraan kan allang dicht zijn.
#define FLOW_MAX_AGE_MS (60 * 1000)

static void add_dhw_flow(cJSON *o)
{
    float    v;
    uint32_t age_ms;
    if (ot_state_get_float(OT_ID_DHW_FLOW_RATE, &v, &age_ms) && age_ms < FLOW_MAX_AGE_MS) {
        cJSON_AddNumberToObject(o, "dhw_flow", roundf(v * 100.0f) / 100.0f);
    }
}

static const char *flow_state_name(void)
{
    switch (ot_gateway_get_dhw_flow_state()) {
    case OT_FLOW_WAITING:     return "waiting";
    case OT_FLOW_OK:          return "ok";
    case OT_FLOW_UNSUPPORTED: return "unsupported";
    case OT_FLOW_NO_ANSWER:   return "no_answer";
    default:                  return "off";
    }
}

static void add_u16(cJSON *o, const char *key, uint8_t id)
{
    uint16_t v;
    if (ot_state_get_u16(id, &v, NULL)) cJSON_AddNumberToObject(o, key, v);
}

// Beller is verantwoordelijk voor free(). NULL bij geheugengebrek.
static char *build_status_json(void)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;

    uint16_t flags = ot_state_status_flags();
    cJSON_AddBoolToObject(root, "flame", (flags & OT_STATUS_S_FLAME)      != 0);
    cJSON_AddBoolToObject(root, "ch",    (flags & OT_STATUS_S_CH_ACTIVE)  != 0);
    cJSON_AddBoolToObject(root, "dhw",   (flags & OT_STATUS_S_DHW_ACTIVE) != 0);
    cJSON_AddBoolToObject(root, "fault", (flags & OT_STATUS_S_FAULT)      != 0);
    cJSON_AddBoolToObject(root, "ch_en", (flags & OT_STATUS_M_CH_ENABLE)  != 0);
    cJSON_AddBoolToObject(root, "dhw_en",(flags & OT_STATUS_M_DHW_ENABLE) != 0);

    add_f88(root, "setpoint",        OT_ID_CONTROL_SETPOINT);
    add_f88(root, "boiler",          OT_ID_BOILER_TEMP);
    add_f88(root, "ret",             OT_ID_RETURN_TEMP);
    add_f88(root, "dhw_temp",        OT_ID_DHW_TEMP);
    add_dhw_flow(root);
    cJSON_AddStringToObject(root, "dhw_flow_poll", flow_state_name());
    add_f88(root, "outside",         OT_ID_OUTSIDE_TEMP);
    add_f88(root, "room",            OT_ID_ROOM_TEMP);
    add_f88(root, "room_setpoint",   OT_ID_ROOM_SETPOINT);
    add_f88(root, "modulation",      OT_ID_MODULATION);
    add_f88(root, "max_modulation",  OT_ID_MAX_MODULATION);
    add_f88(root, "pressure",        OT_ID_CH_PRESSURE);
    add_f88(root, "dhw_setpoint",    OT_ID_DHW_SETPOINT);
    add_f88(root, "max_ch_setpoint", OT_ID_MAX_CH_SETPOINT);
    add_u16(root, "fault_code",      OT_ID_FAULT_FLAGS);
    add_u16(root, "oem_code",        OT_ID_OEM_DIAGNOSTIC);
    add_u16(root, "burner_starts",   OT_ID_BURNER_STARTS);
    add_u16(root, "burner_hours",    OT_ID_BURNER_HOURS);

    ot_gateway_stats_t gw;
    ot_phy_stats_t m, s;
    ot_gateway_get_stats(&gw);
    ot_gateway_get_phy_stats(&m, &s);

    cJSON *st = cJSON_AddObjectToObject(root, "stats");
    if (st) {
        cJSON_AddNumberToObject(st, "requests",  gw.requests);
        cJSON_AddNumberToObject(st, "responses", gw.responses);
        cJSON_AddNumberToObject(st, "timeouts",  gw.response_timeouts);
        cJSON_AddNumberToObject(st, "parity",    gw.parity_errors);
        cJSON_AddNumberToObject(st, "m_framing", m.framing_errors);
        cJSON_AddNumberToObject(st, "s_framing", s.framing_errors);
    }

    const esp_app_desc_t *app = esp_app_get_description();
    cJSON_AddStringToObject(root, "version", app->version);
    cJSON_AddNumberToObject(root, "uptime_s", (double)(esp_timer_get_time() / 1000000));

    const char *ip = wifi_manager_get_ip_str();
    cJSON_AddStringToObject(root, "ip", ip ? ip : "-");

    time_t now; time(&now);
    struct tm t; localtime_r(&now, &t);
    char time_str[24];
    strftime(time_str, sizeof(time_str), "%d-%m-%Y %H:%M:%S", &t);
    cJSON_AddStringToObject(root, "time", time_str);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}

/* ── WebSocket ────────────────────────────────────────────────────────── */

static void ws_add_client(int fd)
{
    for (int i = 0; i < s_ws_count; i++) if (s_ws_fds[i] == fd) return;
    if (s_ws_count < WS_MAX_CLIENTS) s_ws_fds[s_ws_count++] = fd;
}

static void ws_remove_client(int fd)
{
    for (int i = 0; i < s_ws_count; i++) {
        if (s_ws_fds[i] == fd) s_ws_fds[i] = s_ws_fds[--s_ws_count];
    }
}

static void ws_broadcast_status(void)
{
    if (!s_server || s_ws_count == 0) return;

    char *json = build_status_json();
    if (!json) return;

    httpd_ws_frame_t frame = {
        .type    = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len     = strlen(json),
    };

    for (int i = 0; i < s_ws_count;) {
        if (httpd_ws_send_frame_async(s_server, s_ws_fds[i], &frame) != ESP_OK) {
            ws_remove_client(s_ws_fds[i]);
        } else {
            i++;
        }
    }
    free(json);
}

// Aparte taak: de gateway-taak heeft realtime-verplichtingen en mag nooit op
// een socket wachten.
static void ws_push_task(void *arg)
{
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        ws_broadcast_status();
    }
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);

    if (req->method == HTTP_GET) {
        ws_add_client(fd);
        ws_broadcast_status();
        return ESP_OK;
    }

    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        ws_remove_client(fd);
        return ret;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        ws_remove_client(fd);
        return ESP_OK;
    }

    if (ws_pkt.len) {
        uint8_t *buf = calloc(1, ws_pkt.len + 1);
        if (!buf) return ESP_ERR_NO_MEM;
        ws_pkt.payload = buf;
        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        free(buf);
        if (ret != ESP_OK) {
            ws_remove_client(fd);
            return ret;
        }
    }

    return ESP_OK;
}

/* ── Statuspagina ─────────────────────────────────────────────────────── */

static esp_err_t favicon_get_handler(httpd_req_t *req)
{
    static const char SVG[] =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'>"
        "<rect width='32' height='32' rx='6' fill='#1a1a2e'/>"
        "<path d='M16 5c3 4-2 5 0 9 2-1 3-3 3-3 2 3 2 5 2 6a5 5 0 0 1-10 0c0-3 2-5 3-7 1 2 2 2 2 2z'"
        " fill='#00aa44'/>"
        "<rect x='8' y='24' width='16' height='2.5' rx='1.2' fill='#00aa44'/>"
        "</svg>";
    httpd_resp_set_type(req, "image/svg+xml");
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
    return httpd_resp_send(req, SVG, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    static const char PAGE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>OpenTherm Gateway</title><style>" PAGE_CSS
        ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px;max-width:660px}"
        ".tile{background:#222233;border-radius:10px;padding:12px}"
        ".tile .lbl{color:#888;font-size:12px}"
        ".tile .val{font-size:22px;color:#fff;margin-top:2px}"
        ".flags{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:14px}"
        ".chip{background:#222233;border-radius:20px;padding:7px 15px;font-size:14px;color:#666}"
        ".chip.on{background:#00aa44;color:#fff}.chip.fault{background:#c02727;color:#fff}"
        "</style></head><body>"
        "<h1>OpenTherm Gateway</h1>"
        "<p class='meta' id='meta'>verbinden...</p>"
        "<p class='links'><a href='/monitor'>&#128220; Monitor</a>"
        "<a href='/settings'>&#9881; Instellingen</a>"
        "<a href='/update'>&#11014; Firmware</a></p>"
        "<div class='flags'>"
        "<span class='chip' id='c_flame'>Vlam</span>"
        "<span class='chip' id='c_ch'>CV</span>"
        "<span class='chip' id='c_dhw'>Warm water</span>"
        "<span class='chip' id='c_fault'>Storing</span>"
        "</div>"
        "<div class='grid' id='grid'></div>"
        "<div class='box' style='margin-top:14px'><h2>Buscommunicatie</h2>"
        "<div id='stats' style='font-size:13px;line-height:1.7;color:#aaa'></div></div>"
        "<script>"
        "const TILES=[['setpoint','CV setpoint','\\u00b0C'],['boiler','Aanvoer','\\u00b0C'],"
        "['ret','Retour','\\u00b0C'],['modulation','Modulatie','%'],"
        "['dhw_temp','Warm water','\\u00b0C'],['dhw_flow','Tapwaterdebiet','l/min'],"
        "['pressure','Waterdruk','bar'],"
        "['room','Kamer','\\u00b0C'],['room_setpoint','Kamer setpoint','\\u00b0C'],"
        "['outside','Buiten','\\u00b0C'],['dhw_setpoint','WW setpoint','\\u00b0C'],"
        "['max_ch_setpoint','Max CV','\\u00b0C'],['max_modulation','Max modulatie','%']];"
        "function chip(id,on,cls){const e=document.getElementById(id);"
        "e.className='chip'+(on?(cls?' '+cls:' on'):'')}"
        "function apply(d){"
        "chip('c_flame',d.flame);chip('c_ch',d.ch);chip('c_dhw',d.dhw);chip('c_fault',d.fault,'fault');"
        "let h='';for(const[k,lbl,u]of TILES){if(d[k]===undefined)continue;"
        "h+=\"<div class='tile'><div class='lbl'>\"+lbl+\"</div><div class='val'>\"+d[k].toFixed(1)+\" \"+u+\"</div></div>\"}"
        "document.getElementById('grid').innerHTML=h||\"<p style='color:#888'>Nog geen verkeer gezien.</p>\";"
        "const s=d.stats;"
        "document.getElementById('stats').innerHTML="
        "'Verzoeken: '+s.requests+'<br>Antwoorden: '+s.responses+"
        "'<br>Timeouts ketel: <span class=\"'+(s.timeouts?'warn':'ok')+'\">'+s.timeouts+'</span>'+"
        "'<br>Pariteitsfouten: <span class=\"'+(s.parity?'err':'ok')+'\">'+s.parity+'</span>'+"
        "'<br>Framing errors master/slave: <span class=\"'+((s.m_framing+s.s_framing)?'err':'ok')+'\">'"
        "+s.m_framing+' / '+s.s_framing+'</span>';"
        "document.getElementById('meta').textContent="
        "'v'+d.version+' \\u2022 '+d.ip+' \\u2022 '+d.time+' \\u2022 uptime '+Math.floor(d.uptime_s/60)+' min';"
        "}"
        "function connect(){const ws=new WebSocket('ws://'+location.host+'/ws');"
        "ws.onmessage=e=>apply(JSON.parse(e.data));"
        "ws.onclose=()=>setTimeout(connect,2000);ws.onerror=()=>ws.close()}"
        "connect()"
        "</script></body></html>";
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t api_status_get_handler(httpd_req_t *req)
{
    char *json = build_status_json();
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

/* ── Monitorpagina ────────────────────────────────────────────────────── */

static esp_err_t monitor_get_handler(httpd_req_t *req)
{
    static const char PAGE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>OpenTherm Monitor</title><style>" PAGE_CSS
        "table{border-collapse:collapse;width:100%;font-size:13px;"
        "font-family:ui-monospace,Consolas,monospace}"
        "th{text-align:left;color:#888;font-weight:normal;padding:6px 8px;"
        "position:sticky;top:0;background:#1a1a2e}"
        "td{padding:4px 8px;border-top:1px solid #2a2a3e;white-space:nowrap}"
        ".T{color:#00aa44}.B{color:#4a9eff}.G{color:#ff8800}"
        ".wrap{overflow-x:auto}"
        "label{font-size:14px;color:#aaa;margin-right:14px}"
        "</style></head><body>"
        "<a class='back' href='/'>&larr; Terug</a>"
        "<h1>Monitor</h1>"
        "<p class='meta'>T = thermostaat &rarr; ketel &bull; B = ketel &rarr; thermostaat"
        " &bull; G = eigen vraag van de gateway en het antwoord"
        " &bull; <a href='/log.csv' style='color:#00aa44'>download CSV</a></p>"
        "<p><label><input type='checkbox' id='pause'> Pauzeer</label>"
        "<label><input type='checkbox' id='hide0'> Verberg Status (ID 0)</label></p>"
        "<div class='wrap'><table><thead><tr>"
        "<th>tijd</th><th>dir</th><th>frame</th><th>type</th><th>ID</th><th>bericht</th><th>waarde</th>"
        "</tr></thead><tbody id='rows'></tbody></table></div>"
        "<script>"
        "let since=0;const tb=document.getElementById('rows');"
        "const pause=document.getElementById('pause'),hide0=document.getElementById('hide0');"
        "function esc(s){return s.replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]))}"
        "async function poll(){"
        "try{const r=await fetch('/api/log?since='+since);const d=await r.json();"
        "since=d.next;"
        "if(!pause.checked){for(const e of d.entries){"
        "if(hide0.checked&&e.id===0)continue;"
        "const tr=document.createElement('tr');"
        "const t=new Date(e.ms).toISOString().substr(14,9);"
        "tr.innerHTML=\"<td>\"+t+\"</td><td class='\"+e.dir+\"'>\"+e.dir+\"</td><td>\"+e.raw+\"</td><td>\""
        "+e.type+\"</td><td>\"+e.id+\"</td><td>\"+esc(e.name)+\"</td><td>\"+esc(e.val)"
        "+(e.ok?'':\" <span class='err'>PARITEIT</span>\")+\"</td>\";"
        "tb.insertBefore(tr,tb.firstChild);}"
        "while(tb.rows.length>300)tb.deleteRow(-1);}"
        "}catch(err){}"
        "setTimeout(poll,1000)}"
        "poll()"
        "</script></body></html>";
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

#define LOG_BATCH 64

static esp_err_t api_log_get_handler(httpd_req_t *req)
{
    uint32_t since = 0;
    char query[48];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[16];
        if (httpd_query_key_value(query, "since", val, sizeof(val)) == ESP_OK) {
            since = (uint32_t)strtoul(val, NULL, 10);
        }
    }

    ot_log_entry_t *batch = malloc(sizeof(ot_log_entry_t) * LOG_BATCH);
    if (!batch) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }
    size_t n = ot_log_since(since, batch, LOG_BATCH);

    cJSON *root    = cJSON_CreateObject();
    cJSON *entries = cJSON_AddArrayToObject(root, "entries");

    for (size_t i = 0; i < n; i++) {
        ot_frame_t f;
        bool ok = (ot_frame_parse(batch[i].raw, &f) == ESP_OK);

        char raw_str[12], val_str[64];
        snprintf(raw_str, sizeof(raw_str), "%08" PRIX32, batch[i].raw);
        ot_format_value(&f, val_str, sizeof(val_str));

        char dir_str[2] = { batch[i].dir, '\0' };

        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "seq",  batch[i].seq);
        cJSON_AddNumberToObject(e, "ms",   (double)(batch[i].ts_us / 1000));
        cJSON_AddStringToObject(e, "dir",  dir_str);
        cJSON_AddStringToObject(e, "raw",  raw_str);
        cJSON_AddBoolToObject(  e, "ok",   ok);
        cJSON_AddStringToObject(e, "type", ot_msg_type_name(f.type));
        cJSON_AddNumberToObject(e, "id",   f.id);
        cJSON_AddStringToObject(e, "name", ot_msg_name(f.id));
        cJSON_AddStringToObject(e, "val",  val_str);
        cJSON_AddItemToArray(entries, e);
    }

    // Volgende startpunt: hoever we daadwerkelijk gekomen zijn.
    uint32_t next = (n > 0) ? batch[n - 1].seq + 1 : ot_log_next_seq();
    cJSON_AddNumberToObject(root, "next", next);
    free(batch);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

static esp_err_t log_csv_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/csv");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"opentherm.csv\"");
    httpd_resp_send_chunk(req, "ms;dir;frame;parity_ok;type;id;name;value\n", HTTPD_RESP_USE_STRLEN);

    ot_log_entry_t *batch = malloc(sizeof(ot_log_entry_t) * LOG_BATCH);
    if (!batch) {
        httpd_resp_send_chunk(req, NULL, 0);
        return ESP_OK;
    }

    uint32_t seq = 0, end = ot_log_next_seq();
    char line[192];

    while (seq < end) {
        size_t n = ot_log_since(seq, batch, LOG_BATCH);
        if (n == 0) break;

        for (size_t i = 0; i < n; i++) {
            ot_frame_t f;
            bool ok = (ot_frame_parse(batch[i].raw, &f) == ESP_OK);
            char val_str[64];
            ot_format_value(&f, val_str, sizeof(val_str));

            int len = snprintf(line, sizeof(line),
                               "%lld;%c;%08" PRIX32 ";%d;%s;%u;%s;%s\n",
                               batch[i].ts_us / 1000, batch[i].dir, batch[i].raw, ok ? 1 : 0,
                               ot_msg_type_name(f.type), f.id, ot_msg_name(f.id), val_str);
            httpd_resp_send_chunk(req, line, len);
        }
        seq = batch[n - 1].seq + 1;
    }

    free(batch);
    return httpd_resp_send_chunk(req, NULL, 0);
}

/* ── Instellingen ─────────────────────────────────────────────────────── */

static esp_err_t settings_page_get_handler(httpd_req_t *req)
{
    static const char PAGE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>Instellingen</title><style>" PAGE_CSS
        "label{display:block;margin-bottom:10px;font-size:14px;color:#aaa}"
        "input[type=text],input[type=password]{width:100%;box-sizing:border-box;background:#333;"
        "color:#fff;border:1px solid #555;border-radius:6px;padding:10px;font-size:14px;margin-top:4px}"
        "input[type=checkbox]{accent-color:#00aa44;margin-right:8px}"
        ".note{color:#888;font-size:12px;margin-top:8px}"
        ".msg{margin-top:10px;min-height:20px;font-size:14px}"
        "</style></head><body>"
        "<a class='back' href='/'>&larr; Terug</a><h1>Instellingen</h1>"

        "<div class='box'><h2>WiFi</h2>"
        "<label>SSID<input type='text' id='ssid'></label>"
        "<label>Wachtwoord<input type='password' id='pass' placeholder='(leeg = ongewijzigd)'></label>"
        "<button onclick='saveWifi()'>Opslaan</button>"
        "<p class='note'>&#9432; Wordt actief na herstart.</p>"
        "<p class='msg' id='m1'></p></div>"

        "<div class='box'><h2>Signaalinversie</h2>"
        "<label><input type='checkbox' id='imi'>Master in (antwoord van ketel)</label>"
        "<label><input type='checkbox' id='imo'>Master uit (verzoek naar ketel)</label>"
        "<label><input type='checkbox' id='isi'>Slave in (verzoek van thermostaat)</label>"
        "<label><input type='checkbox' id='iso'>Slave uit (antwoord naar thermostaat)</label>"
        "<button onclick='saveInvert()'>Opslaan</button>"
        "<p class='note'>&#9432; Alleen omzetten als je uitsluitend framing errors ziet. "
        "Wordt actief na herstart.</p>"
        "<p class='msg' id='m2'></p></div>"

        "<div class='box'><h2>Tapwaterdebiet</h2>"
        "<label><input type='checkbox' id='flow'>Zelf bij de ketel opvragen</label>"
        "<button onclick='saveFlow()'>Opslaan</button>"
        "<p class='note'>&#9432; De gateway stuurt dan af en toe een eigen leesvraag (ID 19) naar de "
        "ketel, tussen de verzoeken van de thermostaat door. Zet dit uit als de thermostaat "
        "communicatiefouten geeft. Direct actief.</p>"
        "<p class='note' id='fs'></p>"
        "<p class='msg' id='m6'></p></div>"

        "<div class='box'><h2>Logging</h2>"
        "<label><input type='checkbox' id='verb'>Elk frame naar de seri&euml;le monitor</label>"
        "<button onclick='saveVerbose()'>Opslaan</button>"
        "<p class='msg' id='m3'></p></div>"

        "<div class='box'><h2>Loopback-zelftest</h2>"
        "<p class='note' style='margin-top:0'>Verbind OT_MASTER_OUT (GPIO14) met OT_SLAVE_IN (GPIO18) "
        "met een draadje, met de thermostaat losgekoppeld. Er worden 8 frames verstuurd en "
        "teruggelezen.</p>"
        "<button onclick='selftest(this)'>Test uitvoeren</button>"
        "<p class='msg' id='m4'></p></div>"

        "<div class='box'><h2>Fabrieksinstellingen</h2>"
        "<button style='background:#c02727' onclick='factoryReset()'>Alles wissen en herstarten</button>"
        "<p class='msg' id='m5'></p></div>"

        "<script>"
        "const $=id=>document.getElementById(id);"
        "function show(el,txt,ok){el.textContent=txt;el.className='msg '+(ok?'ok':'err')}"
        "async function post(body){const r=await fetch('/api/settings',{method:'POST',"
        "headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});"
        "return[r.ok,await r.text()]}"
        "const FS={off:'uit',waiting:'wacht op antwoord van de ketel',ok:'ketel geeft antwoord',"
        "unsupported:'niet ondersteund door de ketel, opvragen gestopt',"
        "no_answer:'geen antwoord van de ketel, elke 10 minuten een nieuwe poging'};"
        "async function flowState(){try{const d=await(await fetch('/api/status')).json();"
        "$('fs').textContent='Status: '+(FS[d.dhw_flow_poll]||'-')}catch(e){}"
        "setTimeout(flowState,3000)}"
        "flowState();"
        "fetch('/api/settings').then(r=>r.json()).then(d=>{"
        "$('ssid').value=d.ssid;$('imi').checked=d.invert_master_in;"
        "$('imo').checked=d.invert_master_out;$('isi').checked=d.invert_slave_in;"
        "$('iso').checked=d.invert_slave_out;$('verb').checked=d.log_verbose;$('flow').checked=d.dhw_flow_poll});"
        "async function saveWifi(){const[ok,t]=await post({ssid:$('ssid').value,password:$('pass').value});"
        "show($('m1'),t,ok)}"
        "async function saveInvert(){const[ok,t]=await post({invert_master_in:$('imi').checked,"
        "invert_master_out:$('imo').checked,invert_slave_in:$('isi').checked,"
        "invert_slave_out:$('iso').checked});show($('m2'),t,ok)}"
        "async function saveVerbose(){const[ok,t]=await post({log_verbose:$('verb').checked});"
        "show($('m3'),t,ok)}"
        "async function saveFlow(){const[ok,t]=await post({dhw_flow_poll:$('flow').checked});"
        "show($('m6'),t,ok)}"
        "async function factoryReset(){if(!confirm('Alle instellingen wissen?'))return;"
        "const[ok,t]=await post({factory_reset:true});show($('m5'),t,ok)}"
        "async function selftest(btn){btn.disabled=true;show($('m4'),'Bezig...',true);"
        "try{const r=await fetch('/api/selftest',{method:'POST'});const d=await r.json();"
        "show($('m4'),d.message,d.passed)}catch(e){show($('m4'),'Verzoek mislukt',false)}"
        "btn.disabled=false}"
        "</script></body></html>";
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t api_settings_get_handler(httpd_req_t *req)
{
    const settings_t *s = settings_get();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "ssid", s->wifi_ssid);
    cJSON_AddBoolToObject(root, "invert_master_in",  s->invert_master_in);
    cJSON_AddBoolToObject(root, "invert_master_out", s->invert_master_out);
    cJSON_AddBoolToObject(root, "invert_slave_in",   s->invert_slave_in);
    cJSON_AddBoolToObject(root, "invert_slave_out",  s->invert_slave_out);
    cJSON_AddBoolToObject(root, "log_verbose",       s->log_verbose);
    cJSON_AddBoolToObject(root, "dhw_flow_poll",     s->dhw_flow_poll);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

static void restart_cb(void *arg) { (void)arg; esp_restart(); }

static void restart_in_2s(void)
{
    const esp_timer_create_args_t args = { .callback = restart_cb, .name = "restart" };
    esp_timer_handle_t timer;
    if (esp_timer_create(&args, &timer) == ESP_OK) {
        esp_timer_start_once(timer, 2000 * 1000);
    } else {
        esp_restart();
    }
}

static esp_err_t api_settings_post_handler(httpd_req_t *req)
{
    char buf[256];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Geen data");
        return ESP_FAIL;
    }
    buf[len] = '\0';

    cJSON *root = cJSON_Parse(buf);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Ongeldig JSON");
        return ESP_FAIL;
    }

    cJSON *reset = cJSON_GetObjectItem(root, "factory_reset");
    if (cJSON_IsTrue(reset)) {
        cJSON_Delete(root);
        settings_reset();
        httpd_resp_sendstr(req, "Gewist. Herstarten...");
        restart_in_2s();
        return ESP_OK;
    }

    cJSON *ssid = cJSON_GetObjectItem(root, "ssid");
    if (cJSON_IsString(ssid)) {
        cJSON *pass = cJSON_GetObjectItem(root, "password");
        const char *pw = (cJSON_IsString(pass) && pass->valuestring[0]) ? pass->valuestring : NULL;
        settings_set_wifi(ssid->valuestring, pw);
        cJSON_Delete(root);
        httpd_resp_sendstr(req, "WiFi opgeslagen. Herstart om te verbinden.");
        return ESP_OK;
    }

    cJSON *imi = cJSON_GetObjectItem(root, "invert_master_in");
    if (cJSON_IsBool(imi)) {
        settings_set_invert(cJSON_IsTrue(imi),
                            cJSON_IsTrue(cJSON_GetObjectItem(root, "invert_master_out")),
                            cJSON_IsTrue(cJSON_GetObjectItem(root, "invert_slave_in")),
                            cJSON_IsTrue(cJSON_GetObjectItem(root, "invert_slave_out")));
        cJSON_Delete(root);
        httpd_resp_sendstr(req, "Inversie opgeslagen. Herstart om toe te passen.");
        return ESP_OK;
    }

    cJSON *verb = cJSON_GetObjectItem(root, "log_verbose");
    if (cJSON_IsBool(verb)) {
        bool on = cJSON_IsTrue(verb);
        cJSON_Delete(root);
        settings_set_log_verbose(on);
        ot_gateway_set_verbose(on);   // direct actief, geen herstart nodig
        httpd_resp_sendstr(req, on ? "Verbose logging aan." : "Verbose logging uit.");
        return ESP_OK;
    }

    cJSON *flow = cJSON_GetObjectItem(root, "dhw_flow_poll");
    if (cJSON_IsBool(flow)) {
        bool on = cJSON_IsTrue(flow);
        cJSON_Delete(root);
        settings_set_dhw_flow_poll(on);
        ot_gateway_set_dhw_flow_poll(on);   // direct actief, geen herstart nodig
        httpd_resp_sendstr(req, on ? "Opvragen aan." : "Opvragen uit.");
        return ESP_OK;
    }

    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Ongeldig verzoek");
    return ESP_FAIL;
}

static esp_err_t api_selftest_post_handler(httpd_req_t *req)
{
    char message[192];
    int ok = 0;
    esp_err_t result = ot_gateway_selftest(8, &ok, message, sizeof(message));

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "passed", result == ESP_OK);
    cJSON_AddNumberToObject(root, "ok", ok);
    cJSON_AddStringToObject(root, "message", message);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

/* ── OTA ──────────────────────────────────────────────────────────────── */

static const char UPLOAD_PAGE_PRE[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    FAVICON_LINK
    "<title>OTGW OTA</title><style>" PAGE_CSS
    "input[type=file]{margin:1em 0;color:#ccc;display:block}"
    "#progress{display:none;margin-top:1em}"
    "#bar{width:100%;height:20px;background:#333;border-radius:10px;overflow:hidden}"
    "#fill{height:100%;width:0%;background:#00aa44;transition:width .3s}"
    "#status{margin-top:.5em;font-size:14px}"
    "</style></head><body>"
    "<a class='back' href='/'>&larr; Terug</a>"
    "<h1>Firmware update</h1>"
    "<div class='box'>"
    "<p class='meta' style='margin-top:0'>Huidige firmware: ";

static const char UPLOAD_PAGE_POST[] =
    "</p>"
    "<p class='note' style='color:#ff8800;font-size:13px'>&#9888; Tijdens de update en de "
    "herstart daarna staat de OpenTherm-communicatie een halve minuut stil. De ketel valt "
    "dan terug op zijn eigen regeling.</p>"
    "<form id='f'><input type='file' id='fw' accept='.bin'>"
    "<button type='submit' id='btn'>Upload firmware</button></form>"
    "<div id='progress'><div id='bar'><div id='fill'></div></div>"
    "<div id='status'>Uploaden...</div></div></div>"
    "<script>"
    "document.getElementById('f').onsubmit=function(e){"
    "e.preventDefault();"
    "var f=document.getElementById('fw').files[0];"
    "if(!f){alert('Selecteer een .bin bestand');return;}"
    "var xhr=new XMLHttpRequest();"
    "var p=document.getElementById('progress');"
    "var fill=document.getElementById('fill');"
    "var st=document.getElementById('status');"
    "var btn=document.getElementById('btn');"
    "btn.disabled=true;p.style.display='block';"
    "xhr.upload.onprogress=function(e){"
    "if(e.lengthComputable){var pct=Math.round(e.loaded/e.total*100);"
    "fill.style.width=pct+'%';st.textContent='Uploaden: '+pct+'%';}};"
    "xhr.onload=function(){"
    "if(xhr.status==200){"
    "st.textContent='Gelukt! Apparaat herstart...';fill.style.width='100%';"
    "setTimeout(function(){st.textContent='Wachten op apparaat...';fill.style.background='#ff8800';"
    "var iv=setInterval(function(){fetch('/update').then(function(){clearInterval(iv);"
    "st.textContent='Apparaat is terug! Herladen...';fill.style.background='#00aa44';"
    "setTimeout(function(){location.href='/';},500);}).catch(function(){});},2000);},4000);}"
    "else{st.textContent='Fout: '+xhr.responseText;fill.style.background='#c02727';btn.disabled=false;}};"
    "xhr.onerror=function(){st.textContent='Upload mislukt';fill.style.background='#c02727';btn.disabled=false;};"
    "xhr.open('POST','/update',true);"
    "xhr.setRequestHeader('Content-Type','application/octet-stream');"
    "xhr.send(f);};"
    "</script></body></html>";

static esp_err_t update_get_handler(httpd_req_t *req)
{
    const esp_app_desc_t *app = esp_app_get_description();
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send_chunk(req, UPLOAD_PAGE_PRE, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, app->version, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, UPLOAD_PAGE_POST, HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t update_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "OTA update gestart, content length: %d", req->content_len);

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) {
        ESP_LOGE(TAG, "Geen OTA partitie gevonden");
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition");
        return ESP_FAIL;
    }

    esp_ota_handle_t handle;
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA begin failed");
        return ESP_FAIL;
    }

    char buf[1024];
    int total_read = 0;
    int remaining  = req->content_len;

    while (remaining > 0) {
        int n = httpd_req_recv(req, buf, remaining < (int)sizeof(buf) ? remaining : (int)sizeof(buf));
        if (n <= 0) {
            if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
            ESP_LOGE(TAG, "Ontvangstfout");
            esp_ota_abort(handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
            return ESP_FAIL;
        }
        if (esp_ota_write(handle, buf, n) != ESP_OK) {
            ESP_LOGE(TAG, "OTA write mislukt");
            esp_ota_abort(handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA write failed");
            return ESP_FAIL;
        }
        total_read += n;
        remaining  -= n;
        if (total_read % (64 * 1024) == 0)
            ESP_LOGI(TAG, "Geschreven %d / %d bytes", total_read, req->content_len);
    }

    if (esp_ota_end(handle) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA validation failed");
        return ESP_FAIL;
    }
    if (esp_ota_set_boot_partition(part) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Set boot partition failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "OTA geslaagd (%d bytes), herstarten...", total_read);
    httpd_resp_sendstr(req, "OK");
    restart_in_2s();
    return ESP_OK;
}

/* ── Captive portal redirect ──────────────────────────────────────────── */

static esp_err_t captive_redirect_uri_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t captive_redirect_handler(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

/* ── Server ───────────────────────────────────────────────────────────── */

esp_err_t ota_server_start(void)
{
    if (s_server) return ESP_OK;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size       = 8192;
    config.max_uri_handlers = 25;
    config.max_open_sockets = 10;
    config.lru_purge_enable = true;
    // Onder de gateway-taak (prio 10): de OpenTherm-timing gaat voor.
    config.task_priority    = 5;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Server starten mislukt: %s", esp_err_to_name(err));
        return err;
    }

    httpd_uri_t uris[] = {
        { .uri = "/favicon.svg",  .method = HTTP_GET,  .handler = favicon_get_handler       },
        { .uri = "/",             .method = HTTP_GET,  .handler = status_get_handler        },
        { .uri = "/monitor",      .method = HTTP_GET,  .handler = monitor_get_handler       },
        { .uri = "/settings",     .method = HTTP_GET,  .handler = settings_page_get_handler },
        { .uri = "/log.csv",      .method = HTTP_GET,  .handler = log_csv_get_handler       },
        { .uri = "/update",       .method = HTTP_GET,  .handler = update_get_handler        },
        { .uri = "/update",       .method = HTTP_POST, .handler = update_post_handler       },
        { .uri = "/api/status",   .method = HTTP_GET,  .handler = api_status_get_handler    },
        { .uri = "/api/log",      .method = HTTP_GET,  .handler = api_log_get_handler       },
        { .uri = "/api/settings", .method = HTTP_GET,  .handler = api_settings_get_handler  },
        { .uri = "/api/settings", .method = HTTP_POST, .handler = api_settings_post_handler },
        { .uri = "/api/selftest", .method = HTTP_POST, .handler = api_selftest_post_handler },
        { .uri = "/ws", .method = HTTP_GET, .handler = ws_handler,
          .is_websocket = true, .handle_ws_control_frames = true },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_server, &uris[i]);
    }

    // Captive portal detectie-URLs voor Apple, Android en Windows
    const char *captive_uris[] = {
        "/hotspot-detect.html",   // Apple iOS/macOS
        "/generate_204",          // Android
        "/connecttest.txt",       // Windows
        "/ncsi.txt",              // Windows (oud)
        "/success.html",          // Apple alternatief
    };
    for (size_t i = 0; i < sizeof(captive_uris) / sizeof(captive_uris[0]); i++) {
        httpd_uri_t u = { .uri = captive_uris[i], .method = HTTP_GET,
                          .handler = captive_redirect_uri_handler };
        httpd_register_uri_handler(s_server, &u);
    }
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, captive_redirect_handler);

    xTaskCreate(ws_push_task, "ws_push", 4096, NULL, 4, NULL);

    ESP_LOGI(TAG, "Webserver gestart");
    return ESP_OK;
}
