/*
 * =============================================================================
 *  display.c  -  GC9A01 round screen + backlight + LVGL, for BEEWATCH MK-2
 * =============================================================================
 *
 *  The big picture (how a pixel gets from our code to the glass):
 *
 *     our UI code  --->  LVGL  --->  esp_lvgl_port  --->  esp_lcd  --->  SPI  ---> GC9A01
 *   "draw a circle"   works out     hands finished      knows the      sends    shows it
 *                     the pixels    pixel blocks over   GC9A01's       bytes
 *                     in a small    to the LCD driver   commands       on wires
 *                     buffer
 *
 *  The backlight is separate: it is just an LED behind the screen, switched
 *  by a transistor on GPIO21. We blink it on/off 20,000 times per second;
 *  the longer it is "on" in each blink, the brighter it looks. That trick is
 *  called PWM (Pulse Width Modulation), and the ESP32 part that does it in
 *  hardware is called LEDC ("LED Control").
 * =============================================================================
 */
#include "display.h"
#include "board_pins.h"

#include "esp_log.h"              /* ESP_LOGI(...) = print a log line        */
#include "esp_check.h"            /* ESP_RETURN_ON_ERROR helper              */
#include "driver/spi_master.h"    /* SPI bus                                 */
#include "driver/ledc.h"          /* PWM for the backlight                   */
#include "esp_lcd_panel_io.h"     /* "panel IO": how bytes reach the LCD     */
#include "esp_lcd_panel_ops.h"    /* generic LCD commands: reset, on/off ... */
#include "esp_lcd_gc9a01.h"       /* the GC9A01-specific start-up sequence   */
#include "esp_lvgl_port.h"        /* LVGL <-> ESP-IDF glue                   */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Every log line from this file starts with "display" so you can tell
 * where it came from in the serial monitor. */
static const char *TAG = "display";

/* ---------------------------------------------------------------------------
 *  Settings you might want to tweak
 * ------------------------------------------------------------------------- */

/* SPI speed. 40 MHz is safe; the GC9A01 often works at 80 MHz, which makes
 * drawing twice as fast. The plan says: try 80 MHz once everything works. */
#define LCD_SPI_HZ           (40 * 1000 * 1000)

/* Which SPI peripheral to use. The ESP32-S3 has SPI2 and SPI3 for us.
 * (SPI0/1 are busy talking to the flash chip.) */
#define LCD_SPI_HOST         SPI2_HOST

/* LVGL draws into a small piece of RAM (a "draw buffer"), then sends it to
 * the screen. 240 x 40 pixels = 1/6 of the screen per piece. With two
 * buffers, LVGL draws piece 2 while piece 1 is still being sent: faster.
 * Each buffer = 240 * 40 pixels * 2 bytes = 19.2 KB. */
#define LCD_DRAW_LINES       40

/* Backlight PWM: 20 kHz (above human hearing, so no whine) with 10-bit
 * resolution, i.e. 1024 brightness steps (0..1023). */
#define BL_LEDC_TIMER        LEDC_TIMER_0
#define BL_LEDC_CHANNEL      LEDC_CHANNEL_0
#define BL_LEDC_MODE         LEDC_LOW_SPEED_MODE
#define BL_LEDC_RES          LEDC_TIMER_10_BIT
#define BL_LEDC_FREQ_HZ      20000
#define BL_DUTY_MAX          ((1 << 10) - 1)      /* 1023 */

/* ---------------------------------------------------------------------------
 *  "static" variables: remembered between calls, but private to this file
 * ------------------------------------------------------------------------- */
static esp_lcd_panel_handle_t s_panel = NULL;
static esp_lcd_panel_io_handle_t s_io = NULL;    /* raw command channel (sleep in/out) */   /* our handle to the GC9A01  */
static uint8_t s_brightness = 0;                /* last brightness, percent  */
static bool    s_on = false;                    /* is the screen on?         */
static lv_display_t *s_disp = NULL;             /* LVGL's handle             */

/* ---------------------------------------------------------------------------
 *  Backlight
 * ------------------------------------------------------------------------- */
static esp_err_t backlight_init(void)
{
    /* Step 1: a "timer" that produces the 20 kHz rhythm. */
    const ledc_timer_config_t timer = {
        .speed_mode      = BL_LEDC_MODE,
        .duty_resolution = BL_LEDC_RES,
        .timer_num       = BL_LEDC_TIMER,
        .freq_hz         = BL_LEDC_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");

    /* Step 2: a "channel" that connects that rhythm to GPIO21.
     * duty = 0 means "on for 0 % of the time" = backlight off. */
    const ledc_channel_config_t channel = {
        .gpio_num   = BOARD_LCD_BACKLIGHT,
        .speed_mode = BL_LEDC_MODE,
        .channel    = BL_LEDC_CHANNEL,
        .timer_sel  = BL_LEDC_TIMER,
        .duty       = 0,
        .hpoint     = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), TAG, "backlight channel");
    return ESP_OK;
}

void display_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    s_brightness = percent;

    /* Turn 0..100 % into 0..1023 and hand it to the PWM hardware. */
    uint32_t duty = (uint32_t)percent * BL_DUTY_MAX / 100;
    ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty);
    ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
}

uint8_t display_get_brightness(void)
{
    return s_brightness;
}

/* ---------------------------------------------------------------------------
 *  Screen on / off
 * ------------------------------------------------------------------------- */
static uint8_t s_saved_brightness = 70;

void display_set_wake_brightness(uint8_t percent)
{
    s_saved_brightness = percent > 100 ? 100 : percent;
}   /* brightness to restore on "on" */

void display_power(bool on)
{
    if (on == s_on || s_panel == NULL) {
        return;                     /* nothing to do */
    }
    if (on) {
        /* firmware_full: wake the panel from "sleep in" (SLPOUT, 0x11). The
         * GC9A01 needs 5 ms after SLPOUT before it accepts more commands.
         * LVGL drawing is resumed first so the newest frame is sent before
         * the light comes on: no flash of an old picture. */
        esp_lcd_panel_io_tx_param(s_io, 0x11, NULL, 0);
        vTaskDelay(pdMS_TO_TICKS(6));
        esp_lcd_panel_disp_on_off(s_panel, true);   /* GC9A01: show pixels */
        lvgl_port_resume();
        vTaskDelay(pdMS_TO_TICKS(40));              /* one frame */
        display_set_brightness(s_saved_brightness);
    } else {
        s_saved_brightness = s_brightness;          /* remember for later  */
        display_set_brightness(0);                  /* light off first...  */
        esp_lcd_panel_disp_on_off(s_panel, false);  /* ...then the panel   */
        /* firmware_full: "sleep in" (SLPIN, 0x10) cuts the panel's own
         * current to a few uA, and lvgl_port_stop() pauses LVGL's timer so
         * the CPU can nap while the screen is dark. */
        esp_lcd_panel_io_tx_param(s_io, 0x10, NULL, 0);
        lvgl_port_stop();
    }
    s_on = on;
    ESP_LOGI(TAG, "screen %s", on ? "ON" : "OFF");
}

bool display_is_on(void)
{
    return s_on;
}

/* ---------------------------------------------------------------------------
 *  The main start-up function
 * ------------------------------------------------------------------------- */
esp_err_t display_init(void)
{
    ESP_LOGI(TAG, "starting backlight (off for now)");
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");

    /* ---- 1. SPI bus: tell the ESP32 which pins are clock and data. -------
     * The display never talks back, so there is no MISO (input) pin (-1).
     * max_transfer_sz = the largest block we send at once = one draw buffer. */
    ESP_LOGI(TAG, "starting SPI bus at %d MHz", LCD_SPI_HZ / 1000000);
    const spi_bus_config_t bus = {
        .sclk_io_num     = BOARD_LCD_SCK,
        .mosi_io_num     = BOARD_LCD_MOSI,
        .miso_io_num     = -1,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = BOARD_LCD_WIDTH * LCD_DRAW_LINES * sizeof(uint16_t),
    };
    /* SPI_DMA_CH_AUTO: let the DMA engine move the bytes, so the CPU is free
     * to keep drawing while pixels fly out on the wire. */
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO),
                        TAG, "SPI bus");

    /* ---- 2. Panel IO: CS and DC pins, speed, and the command format. ----- */
    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num       = BOARD_LCD_CS,
        .dc_gpio_num       = BOARD_LCD_DC,
        .spi_mode          = 0,          /* clock idles low, data read on rising edge */
        .pclk_hz           = LCD_SPI_HZ,
        .trans_queue_depth = 10,         /* up to 10 transfers waiting in line */
        .lcd_cmd_bits      = 8,          /* GC9A01 commands are 1 byte          */
        .lcd_param_bits    = 8,          /* ...and so are their parameters      */
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST,
                                                 &io_cfg, &io),
                        TAG, "panel IO");
    s_io = io;

    /* ---- 3. The GC9A01 itself. ------------------------------------------
     * rgb_ele_order: this panel stores colours as Blue-Green-Red. If red
     * things show up blue on your screen, change BGR to RGB here. */
    ESP_LOGI(TAG, "starting GC9A01 panel");
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = BOARD_LCD_RST,
        .rgb_ele_order  = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 16,            /* RGB565: 5 bits red, 6 green, 5 blue */
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_gc9a01(io, &panel_cfg, &s_panel),
                        TAG, "GC9A01");

    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "reset");  /* pulse RST */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "init");    /* send setup commands */

    /* IPS panels like this one show colours inverted unless we flip them back. */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_panel, true), TAG, "invert");

    /* Orientation. If text appears mirrored, flip these true/false values. */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(s_panel, true, false), TAG, "mirror");

    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "display on");
    s_on = true;

    /* ---- 4. Start LVGL. ------------------------------------------------
     * esp_lvgl_port creates a FreeRTOS task that runs LVGL's timers (redraws,
     * animations). Default settings: priority 4, 7 KB stack, any CPU core.
     * We pin it to core 1 as the plan says (radios will live on core 0). */
    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_affinity = 1;
    lvgl_cfg.task_stack    = 10 * 1024;   /* firmware_full: games + charts need a little more */
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port");

    /* ---- 5. Tell LVGL about our screen. --------------------------------- */
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle     = io,
        .panel_handle  = s_panel,
        .buffer_size   = BOARD_LCD_WIDTH * LCD_DRAW_LINES,  /* in pixels */
        .double_buffer = true,                              /* see LCD_DRAW_LINES above */
        .hres          = BOARD_LCD_WIDTH,
        .vres          = BOARD_LCD_HEIGHT,
        .monochrome    = false,
        .color_format  = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy  = false,
            .mirror_x = true,      /* must match esp_lcd_panel_mirror() above */
            .mirror_y = false,
        },
        .flags = {
            .buff_dma   = true,    /* buffers in RAM the DMA engine can read  */
            .swap_bytes = true,    /* ESP32 is little-endian, the GC9A01 wants
                                      the high byte of each pixel first       */
        },
    };
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    s_disp = disp;
    if (disp == NULL) {
        ESP_LOGE(TAG, "LVGL could not add the display (out of memory?)");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "display ready: %dx%d, backlight still off",
             BOARD_LCD_WIDTH, BOARD_LCD_HEIGHT);
    return ESP_OK;
}

void display_set_rotation(uint8_t quarter_turns)
{
    if (s_disp == NULL) {
        return;
    }
    /* esp_lvgl_port turns this into GC9A01 swap_xy / mirror commands (no
     * software rotation, so it costs nothing per frame). The display is
     * round and square (240x240), so every page fits in every rotation. */
    static const lv_display_rotation_t R[4] = {
        LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90,
        LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270,
    };
    lv_display_set_rotation(s_disp, R[quarter_turns & 3]);
    lv_obj_invalidate(lv_screen_active());
}
