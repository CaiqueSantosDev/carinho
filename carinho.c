#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"
#include "hardware/pwm.h"
#include "hardware/i2c.h"
#include "inc/ssd1306.h"
#include <ws2812.pio.h>

// =================== CONFIGURAÇÕES =====================
#define WIFI_SSID     "Internet"
#define WIFI_PASS     "Regeddit"
#define PORT          8080

// Ponte H
#define N1 17  // PWM possível
#define N2 16  // PWM possível
#define N3 8   // PWM possível
#define N4 9   // PWM possível

#define MOTOR_PWM_MAX 65535  // Valor máximo para controle de potência (100%)
#define MOTOR_POTENCIA 65535 // Ajuste aqui a potência (ex: 50 mil = ~76%)

// Servo
#define SERVO_GPIO 19
uint slice_num;

// I2C para display
#define I2C_SDA 14
#define I2C_SCL 15

// WS2812
#define WS2812_PIN 7
#define NUM_PIXELS 25

// Farol
#define PIN_FAROL 20

// Buzzer
#define BUZZER_PIN 21
absolute_time_t beep_timeout;
bool beep_ativo = false;

// Display
uint8_t ssd[ssd1306_buffer_length];
struct render_area frame_area = {
    .start_column = 0,
    .end_column = ssd1306_width - 1,
    .start_page = 0,
    .end_page = ssd1306_n_pages - 1
};

// ------------------- FUNÇÕES DE MOTOR ------------------
void parar() {
    pwm_set_gpio_level(N1, 0); pwm_set_gpio_level(N2, 0);
    pwm_set_gpio_level(N3, 0); pwm_set_gpio_level(N4, 0);
}

void setup_motor_pins_pwm() {
    gpio_set_function(N1, GPIO_FUNC_PWM);
    gpio_set_function(N2, GPIO_FUNC_PWM);
    gpio_set_function(N3, GPIO_FUNC_PWM);
    gpio_set_function(N4, GPIO_FUNC_PWM);

    uint slice_n1 = pwm_gpio_to_slice_num(N1);
    uint slice_n2 = pwm_gpio_to_slice_num(N2);
    uint slice_n3 = pwm_gpio_to_slice_num(N3);
    uint slice_n4 = pwm_gpio_to_slice_num(N4);

    pwm_set_wrap(slice_n1, MOTOR_PWM_MAX);
    pwm_set_wrap(slice_n2, MOTOR_PWM_MAX);
    pwm_set_wrap(slice_n3, MOTOR_PWM_MAX);
    pwm_set_wrap(slice_n4, MOTOR_PWM_MAX);

    pwm_set_enabled(slice_n1, true);
    pwm_set_enabled(slice_n2, true);
    pwm_set_enabled(slice_n3, true);
    pwm_set_enabled(slice_n4, true);

    parar(); // Garante que inicie parado
}

void frente() {
    pwm_set_gpio_level(N1, MOTOR_POTENCIA); pwm_set_gpio_level(N2, 0);
    pwm_set_gpio_level(N3, 0); pwm_set_gpio_level(N4, MOTOR_POTENCIA);
}

void tras() {
    pwm_set_gpio_level(N1, 0); pwm_set_gpio_level(N2, MOTOR_POTENCIA);
    pwm_set_gpio_level(N3, MOTOR_POTENCIA); pwm_set_gpio_level(N4, 0);
}

void direita() {
    pwm_set_gpio_level(N1, MOTOR_POTENCIA); pwm_set_gpio_level(N2, 0);
    pwm_set_gpio_level(N3, MOTOR_POTENCIA); pwm_set_gpio_level(N4, 0);
}

void esquerda() {
    pwm_set_gpio_level(N1, 0); pwm_set_gpio_level(N2, MOTOR_POTENCIA);
    pwm_set_gpio_level(N3, 0); pwm_set_gpio_level(N4, MOTOR_POTENCIA);
}

// -------------------- SERVO ATAQUE ---------------------
void setup_servo() {
    gpio_set_function(SERVO_GPIO, GPIO_FUNC_PWM);
    slice_num = pwm_gpio_to_slice_num(SERVO_GPIO);
    pwm_set_clkdiv(slice_num, 125.0f);
    pwm_set_wrap(slice_num, 19999);
    pwm_set_enabled(slice_num, true);
}

void set_servo_pulse(float pulse_ms) {
    uint16_t level = (uint16_t)((pulse_ms / 20.0f) * 20000);
    pwm_set_gpio_level(SERVO_GPIO, level);
}

void nao_ataque() {
    set_servo_pulse(1.4f); // centro
}

void ataque() {
    set_servo_pulse(2.4f); // lateral
}

// ------------------- BUZZER PWM ------------------------
void pwm_init_buzzer(uint pin) {
    gpio_set_function(pin, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(pin);
    pwm_config config = pwm_get_default_config();
    pwm_config_set_clkdiv(&config, clock_get_hz(clk_sys) / (3500 * 4096));
    pwm_init(slice, &config, true);
    pwm_set_gpio_level(pin, 0);
}

void beep_async(uint pin, uint duration_ms) {
    pwm_set_gpio_level(pin, 4000);
    beep_ativo = true;
    beep_timeout = make_timeout_time_ms(duration_ms);
}

void verificar_beep_timeout(uint pin) {
    if (beep_ativo && time_reached(beep_timeout)) {
        pwm_set_gpio_level(pin, 0);
        beep_ativo = false;
    }
}

// ------------------ DISPLAY SSD1306 ---------------------
void init_display() {
    i2c_init(i2c1, ssd1306_i2c_clock * 1000);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);
    gpio_pull_up(I2C_SCL);
    ssd1306_init();
    calculate_render_area_buffer_length(&frame_area);
    memset(ssd, 0, ssd1306_buffer_length);
    render_on_display(ssd, &frame_area);
}

void mostrar_ip_porta(uint8_t *ip, int porta) {
    memset(ssd, 0, ssd1306_buffer_length);

    char l1[24], l2[24], l3[24], l4[24];
    snprintf(l1, sizeof(l1), "Conectado ao Wi-Fi");

    // Gera IP completo em string
    snprintf(l2, sizeof(l2), "IP: %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);

    // Se o IP for muito longo, quebra em duas linhas
    if (strlen(l2) > 21) {
        // Divide a parte "IP: " e o restante
        char *resto = strchr(l2, ' '); // acha o espaço depois de "IP:"
        if (resto) {
            snprintf(l3, sizeof(l3), "IP:%.*s", 12, resto + 1);  // parte 1
            snprintf(l4, sizeof(l4), "%s", resto + 13);          // parte 2
        }
    } else {
        snprintf(l3, sizeof(l3), "%s", l2);
        l4[0] = '\0';
    }

    snprintf(l2, sizeof(l2), "Porta: %d", porta);

    // Exibe
    ssd1306_draw_string(ssd, 0, 0, l1);
    ssd1306_draw_string(ssd, 0, 18, l3);
    if (l4[0] != '\0')
        ssd1306_draw_string(ssd, 0, 28, l4);
    ssd1306_draw_string(ssd, 0, 45, l2);

    render_on_display(ssd, &frame_area);
}


// ------------------ WS2812 LED RGB ----------------------
void ws2812_init(PIO pio, int sm) {
    uint offset = pio_add_program(pio, &ws2812_program);
    ws2812_program_init(pio, sm, offset, WS2812_PIN, 800000, false);
}

static inline void put_pixel(uint32_t pixel_grb) {
    uint8_t r = (pixel_grb >> 16) & 0xFF;
    uint8_t g = (pixel_grb >> 8) & 0xFF;
    uint8_t b = pixel_grb & 0xFF;

    r /= 32; g /= 32; b /= 32;
    uint32_t dim = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    pio_sm_put_blocking(pio0, 0, dim << 8u);
}

// ================ TCP/IP CALLBACKS =====================
static err_t tcp_recv_callback(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    if (!p) {
        tcp_close(tpcb);
        return ERR_OK;
    }

    char comando[32];
    int len = p->len < sizeof(comando) - 1 ? p->len : sizeof(comando) - 1;
    memcpy(comando, p->payload, len);
    comando[len] = '\0';

    printf("Comando recebido: %s\n", comando);

    if      (strcmp(comando, "PARAR") == 0)        parar();
    else if (strcmp(comando, "FRENTE") == 0)       frente();
    else if (strcmp(comando, "TRAS") == 0)         tras();
    else if (strcmp(comando, "DIREITA") == 0)      direita();
    else if (strcmp(comando, "ESQUERDA") == 0)     esquerda();
    else if (strcmp(comando, "BUZINA") == 0)       beep_async(BUZZER_PIN, 300);
    else if (strcmp(comando, "FAROU") == 0)        gpio_put(PIN_FAROL, 1);
    else if (strcmp(comando, "FAROU_OFF") == 0)    gpio_put(PIN_FAROL, 0);
    else if (strcmp(comando, "ATAQUE") == 0)       ataque();
    else if (strcmp(comando, "NAO_ATAQUE") == 0)   nao_ataque();
    else                                           printf("Comando inválido\n");

    pbuf_free(p);
    tcp_write(tpcb, "OK", 2, TCP_WRITE_FLAG_COPY);
    return ERR_OK;
}

static err_t tcp_accept_callback(void *arg, struct tcp_pcb *newpcb, err_t err) {
    tcp_recv(newpcb, tcp_recv_callback);
    return ERR_OK;
}

static void start_tcp_server(void) {
    struct tcp_pcb *pcb = tcp_new();
    if (!pcb || tcp_bind(pcb, IP_ADDR_ANY, PORT) != ERR_OK) {
        printf("Erro iniciando servidor TCP\n");
        return;
    }
    pcb = tcp_listen(pcb);
    tcp_accept(pcb, tcp_accept_callback);
    printf("Servidor TCP na porta %d\n", PORT);
}

// ======================== MAIN =========================
int main() {
    stdio_init_all();

    gpio_init(PIN_FAROL);
    gpio_set_dir(PIN_FAROL, GPIO_OUT);
    gpio_put(PIN_FAROL, 1);

    if (cyw43_arch_init()) {
        printf("Erro Wi-Fi\n");
        return 1;
    }

    setup_motor_pins_pwm();
    setup_servo();
    pwm_init_buzzer(BUZZER_PIN);
    ws2812_init(pio0, 0);

    cyw43_arch_enable_sta_mode();
    printf("Conectando Wi-Fi...\n");

    if (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASS, CYW43_AUTH_WPA2_AES_PSK, 30000)) {
        printf("Falha Wi-Fi\n");
        return 1;
    }

    uint8_t *ip = (uint8_t *)&cyw43_state.netif[0].ip_addr.addr;
    printf("Conectado: %d.%d.%d.%d\n", ip[0], ip[1], ip[2], ip[3]);

    init_display();
    mostrar_ip_porta(ip, PORT);

    for (int i = 0; i < NUM_PIXELS; i++) put_pixel(0x0000FF); // azul

    start_tcp_server();

    while (true) {
        cyw43_arch_poll();
        verificar_beep_timeout(BUZZER_PIN);
        sleep_ms(10);
    }

    cyw43_arch_deinit();
    return 0;
}
