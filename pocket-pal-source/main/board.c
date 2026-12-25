// Pins, start-up order and panel settings follow Elecrow's example for this board
// (github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen).
#include "board.h"
#include <stdatomic.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "esp_attr.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define SDA 38
#define SCL 39
#define ENC_A 42
#define ENC_B 4
#define BACKLIGHT 6
#define AMBIENT 43
#define LCD_CS 16
#define LCD_SCK 2
#define LCD_SDA 1
// on the PCF8574 helper chip
#define X_TOUCH_RST 0
#define X_TOUCH_INT 2
#define X_LCD_POWER 3
#define X_LCD_RST 4
#define X_BUTTON 5

static const char *TAG = "board";
static i2c_master_dev_handle_t xio, touch;
static uint8_t xio_out = 0xFF;                   // 1 also means "input"
static esp_lcd_panel_handle_t panel;
static uint16_t *fbs[2]; static int back;
static SemaphoreHandle_t frame_done;
static atomic_int turns;

static void ms(int n) { vTaskDelay(pdMS_TO_TICKS(n)); }
static void xio_set(int bit, int on) {
    xio_out = on ? xio_out | 1 << bit : xio_out & ~(1 << bit);
    esp_err_t e = i2c_master_transmit(xio, &xio_out, 1, 50);
    if (e != ESP_OK) ESP_LOGE(TAG, "helper chip: %s", esp_err_to_name(e));
}

static void lcd_send(int v) {                    // 9 bits, the first says command (0) or data (1)
    for (int i = 8; i >= 0; i--) {
        gpio_set_level(LCD_SCK, 0); gpio_set_level(LCD_SDA, v >> i & 1); esp_rom_delay_us(1);
        gpio_set_level(LCD_SCK, 1); esp_rom_delay_us(1);
    }
    gpio_set_level(LCD_SCK, 0);
}
static void lcd_cmd(const uint8_t *d, int n) {
    gpio_set_level(LCD_CS, 0); lcd_send(d[0]);
    for (int i = 1; i < n; i++) lcd_send(0x100 | d[i]);
    gpio_set_level(LCD_CS, 1);
}
#define C(...) do { static const uint8_t d_[] = {__VA_ARGS__}; lcd_cmd(d_, sizeof d_); } while (0)
static void st7701_start(void) {
    C(0xFF, 0x77, 0x01, 0x00, 0x00, 0x10);
    C(0xC0, 0x3B, 0x00); C(0xC1, 0x0B, 0x02); C(0xC2, 0x00, 0x02); C(0xCC, 0x10); C(0xCD, 0x08);
    C(0xB0, 0x02, 0x13, 0x1B, 0x0D, 0x10, 0x05, 0x08, 0x07, 0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D);
    C(0xB1, 0x05, 0x13, 0x1B, 0x0D, 0x11, 0x05, 0x08, 0x07, 0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D);
    C(0xFF, 0x77, 0x01, 0x00, 0x00, 0x11);
    C(0xB0, 0x5D); C(0xB1, 0x43); C(0xB2, 0x81); C(0xB3, 0x80); C(0xB5, 0x43); C(0xB7, 0x85); C(0xB8, 0x20);
    C(0xC1, 0x78); C(0xC2, 0x78); C(0xD0, 0x88);
    C(0xE0, 0x00, 0x00, 0x02);
    C(0xE1, 0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20);
    C(0xE2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
    C(0xE3, 0x00, 0x00, 0x11, 0x00); C(0xE4, 0x22, 0x00);
    C(0xE5, 0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
    C(0xE6, 0x00, 0x00, 0x11, 0x00); C(0xE7, 0x22, 0x00);
    C(0xE8, 0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
    C(0xEB, 0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00);
    C(0xED, 0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF, 0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF);
    C(0xEF, 0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F);
    C(0xFF, 0x77, 0x01, 0x00, 0x00, 0x13); C(0xEF, 0x08);
    C(0xFF, 0x77, 0x01, 0x00, 0x00, 0x00);
    C(0x36, 0x08); C(0x3A, 0x60);
    C(0x11); ms(100);
    C(0x29); ms(50);
}

static bool IRAM_ATTR on_frame(esp_lcd_panel_handle_t p, const esp_lcd_rgb_panel_event_data_t *e, void *ctx) {
    BaseType_t woke = pdFALSE;
    xSemaphoreGiveFromISR(frame_done, &woke);
    return woke == pdTRUE;
}
static void knob_poll(void *arg) {               // every millisecond; both contacts must hold still for 2 ms
    static uint8_t ha = 0xFF, a = 1;
    ha = ha << 1 | gpio_get_level(ENC_A);
    uint8_t now = (ha & 3) == 3 ? 1 : (ha & 3) == 0 ? 0 : a;
    if (now && !a) atomic_fetch_add(&turns, gpio_get_level(ENC_B) ? 1 : -1);
    a = now;
}
static void pwm(int ch, int pin) {
    ledc_channel_config_t c = {.gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = ch, .timer_sel = LEDC_TIMER_0, .duty = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}
static void level(int ch, int percent) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, ch, percent * 255 / 100); ledc_update_duty(LEDC_LOW_SPEED_MODE, ch);
}
void board_light(int p) { level(0, p); }
void board_glow(int p) { level(1, p); }

void board_init(void) {
    ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT, .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    pwm(0, BACKLIGHT); pwm(1, AMBIENT);

    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bc = {.i2c_port = I2C_NUM_0, .sda_io_num = SDA, .scl_io_num = SCL, .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x21, .scl_speed_hz = 100000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &xio));
    dc.device_address = 0x15; dc.scl_speed_hz = 400000;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &touch));

    xio_set(X_LCD_POWER, 1); ms(100);
    xio_set(X_LCD_RST, 1); ms(100); xio_set(X_LCD_RST, 0); ms(120); xio_set(X_LCD_RST, 1); ms(120);
    xio_set(X_TOUCH_RST, 1); ms(100); xio_set(X_TOUCH_RST, 0); ms(120); xio_set(X_TOUCH_RST, 1); ms(120);
    xio_set(X_TOUCH_INT, 1); ms(120);

    gpio_config_t g = {.pin_bit_mask = 1ULL << LCD_CS | 1ULL << LCD_SCK | 1ULL << LCD_SDA, .mode = GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&g));
    gpio_set_level(LCD_CS, 1); gpio_set_level(LCD_SCK, 0);
    st7701_start();

    frame_done = xSemaphoreCreateBinary();
    esp_lcd_rgb_panel_config_t pc = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {.pclk_hz = 12000000, .h_res = 480, .v_res = 480, .hsync_front_porch = 10, .hsync_pulse_width = 4, .hsync_back_porch = 20,
                    .vsync_front_porch = 10, .vsync_pulse_width = 4, .vsync_back_porch = 20},
        .data_width = 16, .bits_per_pixel = 16, .num_fbs = 2, .bounce_buffer_size_px = 480 * 20, .dma_burst_size = 64,
        .hsync_gpio_num = 15, .vsync_gpio_num = 7, .de_gpio_num = 40, .pclk_gpio_num = 41, .disp_gpio_num = -1,
        // The panel is set to blue-green-red order, so the red wires carry our blue bits and the other way round.
        // (Elecrow's example swaps the colors of every pixel instead.)
        .data_gpio_nums = {46, 3, 8, 18, 17, 14, 13, 12, 11, 10, 9, 5, 45, 48, 47, 21},
        .flags = {.fb_in_psram = true},
    };
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&pc, &panel));
    esp_lcd_rgb_panel_event_callbacks_t cb = {.on_frame_buf_complete = on_frame};
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(panel, &cb, NULL));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(panel, 2, (void **)&fbs[0], (void **)&fbs[1]));
    back = 1;

    gpio_config_t e = {.pin_bit_mask = 1ULL << ENC_A | 1ULL << ENC_B, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&e));
    esp_timer_handle_t tm; esp_timer_create_args_t ta = {.callback = knob_poll, .name = "knob"};
    ESP_ERROR_CHECK(esp_timer_create(&ta, &tm));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tm, 1000));
}

uint16_t *board_canvas(void) { return fbs[back]; }
void board_show(void) {
    esp_lcd_panel_draw_bitmap(panel, 0, 0, 480, 480, fbs[back]);
    back ^= 1;
    xSemaphoreTake(frame_done, 0);
    xSemaphoreTake(frame_done, pdMS_TO_TICKS(60));
}
int board_turns(void) { return atomic_exchange(&turns, 0); }
bool board_button(void) {
    static uint8_t h = 0xFF; static bool down; uint8_t v;
    if (i2c_master_receive(xio, &v, 1, 20) != ESP_OK) return false;
    h = h << 1 | (v >> X_BUTTON & 1);
    bool was = down;
    if ((h & 7) == 0) down = true; else if ((h & 7) == 7) down = false;
    return down && !was;
}
touch_t board_touch(int *x, int *y) {
    static bool on, swiped; static int x0, y0, lx, ly, miss; static int64_t t0;
    uint8_t reg = 0x02, d[5];                    // number of fingers, x high, x low, y high, y low
    bool now = false; int tx = 0, ty = 0;
    if (i2c_master_transmit_receive(touch, &reg, 1, d, 5, 20) == ESP_OK && (d[0] & 15) > 0 && (d[0] & 15) < 6) {
        tx = (d[1] & 15) << 8 | d[2]; ty = ((d[3] & 15) << 8 | d[4]) - 20;           // the example's correction
        now = tx < 480;
        ty = ty < 0 ? 0 : ty > 479 ? 479 : ty;
    }
    if (now) {
        miss = 0; lx = tx; ly = ty;
        if (!on) { on = true; swiped = false; x0 = tx; y0 = ty; t0 = esp_timer_get_time(); }
        else if (!swiped && abs(tx - x0) > 60 && abs(tx - x0) > abs(ty - y0)) { swiped = true; return tx < x0 ? TOUCH_LEFT : TOUCH_RIGHT; }
    } else if (on && ++miss >= 2) {
        on = false;
        if (!swiped && abs(lx - x0) < 40 && abs(ly - y0) < 40 && esp_timer_get_time() - t0 < 1500000) { *x = lx; *y = ly; return TOUCH_TAP; }
    }
    return TOUCH_NONE;
}
