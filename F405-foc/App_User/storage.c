#include "storage.h"
#include <math.h>
#include <string.h>

void storage_init(storage_t *s, int (*write_storage)(void *, uint32_t), int (*read_storage)(void *, uint32_t)) {
    s->write_storage = write_storage;
    s->read_storage = read_storage;
}

int storage_save_config(storage_t *s) {
    s->memory.valid_SOF = SOF_FLAG;
    s->memory.valid_EOF = EOF_FLAG;
    return (s->write_storage(&s->memory, sizeof(s->memory)) == 0) ? 0 : -1;
}

int storage_read_config(storage_t *s) {
    if (s->read_storage(&s->memory, sizeof(s->memory)) != 0) return -1;

    if (s->memory.valid_SOF != SOF_FLAG ||
        s->memory.valid_EOF != EOF_FLAG ||
        !isfinite(s->memory.current_sens.scale) ||
        s->memory.current_sens.scale <= 0.0f ||
        !isfinite(s->memory.voltage_sens.scale) ||
        s->memory.voltage_sens.scale <= 0.0f ||
        s->memory.motor_config.pole_pairs == 0U) {
        storage_default_config(s);
    }
    /* Clamp legacy 500 Hz MA730 PLL bandwidth in saved Flash: 500 Hz amplifies
     * 14-bit magnetic Hall jitter into >100 RPM velocity roar in speed/pos loops. */
    if (!isfinite(s->memory.encoder_config.pll_filt_bandwidth) ||
        s->memory.encoder_config.pll_filt_bandwidth > 140.0f ||
        s->memory.encoder_config.pll_filt_bandwidth < 85.0f) {
        s->memory.encoder_config.pll_filt_bandwidth = 110.0f;
        s->memory.encoder_config.pll_filt_damping_ratio = 0.95f;
    }
    return 0;
}

void storage_default_config(storage_t *s) {
    s->memory.general.device_id = 0U;
    s->memory.motor_config.foc_mode = FOC_MODE_SENSORED;
    s->memory.motor_config.motor_mode = MOTOR_MODE_DISABLE;
    s->memory.motor_config.pole_pairs = FOC_V2_DEFAULT_POLE_PAIRS;
    s->memory.motor_config.kv = 15.5f;
    s->memory.motor_config.Rs = 8.62f;
    s->memory.motor_config.Ld = 0.0042f;
    s->memory.motor_config.Lq = 0.0062f;
    s->memory.motor_config.flux_linkage = 0.02905f;
    s->memory.motor_config.pwm_freq = BLDC_PWM_FREQ;
    s->memory.motor_config.gear_ratio = 1.0f;
    s->memory.motor_config.max_current_amp = 1.3f;

    /* PM6010 quiet 150 Hz current loop bandwidth */
    s->memory.id_control.kp = 1.98f;
    s->memory.id_control.ki = 4060.0f;
    s->memory.id_control.e_deadband = 0.0f;

    s->memory.iq_control.kp = 2.93f;
    s->memory.iq_control.ki = 4060.0f;
    s->memory.iq_control.e_deadband = 0.0f;

    s->memory.speed_control.kp = 0.0075f;
    s->memory.speed_control.ki = 0.30f;
    s->memory.speed_control.out_max = 1.3f;
    s->memory.speed_control.e_deadband = 0.0f;

    s->memory.position_control.kp = 4.0f;
    s->memory.position_control.ki = 0.0f;
    s->memory.position_control.kd = 0.03f;
    s->memory.position_control.out_max = 300.0f;
    s->memory.position_control.e_deadband = 0.0f;
    s->memory.position_control.derivative_fc_lpf = 25.0f;

    s->memory.impedance_control.kp = 0.05f;
    s->memory.impedance_control.kd = 0.002f;
    s->memory.impedance_control.max_out = FOC_V2_DEFAULT_MAX_CURRENT;

    s->memory.field_weakening.kp = 0.1f;
    s->memory.field_weakening.ki = 1.0f;
    s->memory.field_weakening.out_min = -1.0f;
    s->memory.field_weakening.enable = 0;

    s->memory.mtpa.enable = 0;

    /* foc_v2: DRV8323RS internal CSA + R015 (15 mOhm) low-side shunts */
    s->memory.current_sens.scale = FOC_V2_CURRENT_SENSE_SCALE;
    s->memory.current_sens.ia_offset = 0.0f;
    s->memory.current_sens.ib_offset = 0.0f;
    s->memory.current_sens.ic_offset = 0.0f;

    /* foc_v2: R53 = 150k, R54 = 10k -> 16.0x divider on PA6 (ADC1_IN6) */
    s->memory.voltage_sens.scale = FOC_V2_VBUS_SENSE_SCALE;
    s->memory.voltage_sens.v_offset = 0.0f;
    s->memory.voltage_sens.filter_fc = 20.0f;

    /* foc_v2: MA730 / MA732 14-bit SPI3 encoder (exact 360 / 16384 deg/count) */
    s->memory.encoder_config.scale = FOC_V2_ENCODER_DEG_SCALE;
    s->memory.encoder_config.elec_phase_offset_deg = 0.0f;
    s->memory.encoder_config.mech_offset_deg = 0.0f;
    s->memory.encoder_config.is_dir_reverse = 1;
    s->memory.encoder_config.pll_filt_bandwidth = 110.0f;
    s->memory.encoder_config.pll_filt_damping_ratio = 0.95f;
    memset(s->memory.encoder_config.error_comp_deg, 0, sizeof(s->memory.encoder_config.error_comp_deg));
}

void storage_copy_to_local(storage_t *s, foc_t *hfoc) {
    hfoc->motor.device_id = s->memory.general.device_id;
    hfoc->foc_mode = s->memory.motor_config.foc_mode;
    hfoc->motor_mode = s->memory.motor_config.motor_mode;
    hfoc->pole_pairs = s->memory.motor_config.pole_pairs;
    hfoc->kv = s->memory.motor_config.kv;
    hfoc->Rs = s->memory.motor_config.Rs;
    hfoc->Ld = s->memory.motor_config.Ld;
    hfoc->Lq = s->memory.motor_config.Lq;
    hfoc->flux_linkage = s->memory.motor_config.flux_linkage;
    hfoc->gear_ratio = s->memory.motor_config.gear_ratio;
    hfoc->max_current = s->memory.motor_config.max_current_amp;

    hfoc->id_ctrl.kp = s->memory.id_control.kp;
    hfoc->id_ctrl.ki = s->memory.id_control.ki;
    hfoc->id_ctrl.e_deadband = s->memory.id_control.e_deadband;

    hfoc->iq_ctrl.kp = s->memory.iq_control.kp;
    hfoc->iq_ctrl.ki = s->memory.iq_control.ki;
    hfoc->iq_ctrl.e_deadband = s->memory.iq_control.e_deadband;

    hfoc->speed_ctrl.kp = s->memory.speed_control.kp;
    hfoc->speed_ctrl.ki = s->memory.speed_control.ki;
    pid_set_out_constraint(&hfoc->speed_ctrl, s->memory.speed_control.out_max, -s->memory.speed_control.out_max);
    hfoc->speed_ctrl.e_deadband = s->memory.speed_control.e_deadband;

    hfoc->pos_ctrl.kp = s->memory.position_control.kp;
    hfoc->pos_ctrl.ki = s->memory.position_control.ki;
    hfoc->pos_ctrl.kd = s->memory.position_control.kd;
    pid_set_out_constraint(&hfoc->pos_ctrl, s->memory.position_control.out_max, -s->memory.position_control.out_max);
    hfoc->pos_ctrl.e_deadband = s->memory.position_control.e_deadband;
    pid_set_d_filter_fc(&hfoc->pos_ctrl, s->memory.position_control.derivative_fc_lpf);

    impedance_set_stiffness(&hfoc->impedance_ctrl, s->memory.impedance_control.kp);
    impedance_set_damping(&hfoc->impedance_ctrl, s->memory.impedance_control.kd);
    impedance_set_max_out(&hfoc->impedance_ctrl, s->memory.impedance_control.max_out);

    hfoc->fw_ctrl.kp = s->memory.field_weakening.kp;
    hfoc->fw_ctrl.ki = s->memory.field_weakening.ki;
    pid_set_out_constraint(&hfoc->fw_ctrl, 0.0f, s->memory.field_weakening.out_min);
    hfoc->fw_enable = s->memory.field_weakening.enable;

    hfoc->mtpa_enable = s->memory.mtpa.enable;

    hfoc->motor.current_sense_gain = s->memory.current_sens.scale;
    hfoc->motor.ia_offset = s->memory.current_sens.ia_offset;
    hfoc->motor.ib_offset = s->memory.current_sens.ib_offset;
    hfoc->motor.ic_offset = s->memory.current_sens.ic_offset;

    hfoc->motor.vbus_sense_gain = s->memory.voltage_sens.scale;
    hfoc->motor.vbus_sense_offset = s->memory.voltage_sens.v_offset;
}

void storage_copy_from_local(storage_t *s, foc_t *hfoc) {
    s->memory.motor_config.foc_mode = hfoc->foc_mode;
    /* Never persist an active motor drive state across power-cycle for safety */
    s->memory.motor_config.motor_mode = MOTOR_MODE_DISABLE;
    s->memory.motor_config.pole_pairs = hfoc->pole_pairs;
    s->memory.motor_config.kv = hfoc->kv;
    s->memory.motor_config.Rs = hfoc->Rs;
    s->memory.motor_config.Ld = hfoc->Ld;
    s->memory.motor_config.Lq = hfoc->Lq;
    s->memory.motor_config.flux_linkage = hfoc->flux_linkage;
    s->memory.motor_config.gear_ratio = hfoc->gear_ratio;
    s->memory.motor_config.max_current_amp = hfoc->max_current;

    s->memory.id_control.kp = hfoc->id_ctrl.kp;
    s->memory.id_control.ki = hfoc->id_ctrl.ki;
    s->memory.id_control.e_deadband = hfoc->id_ctrl.e_deadband;

    s->memory.iq_control.kp = hfoc->iq_ctrl.kp;
    s->memory.iq_control.ki = hfoc->iq_ctrl.ki;
    s->memory.iq_control.e_deadband = hfoc->iq_ctrl.e_deadband;

    s->memory.speed_control.kp = hfoc->speed_ctrl.kp;
    s->memory.speed_control.ki = hfoc->speed_ctrl.ki;
    s->memory.speed_control.out_max = hfoc->speed_ctrl.out_max;
    s->memory.speed_control.e_deadband = hfoc->speed_ctrl.e_deadband;

    s->memory.position_control.kp = hfoc->pos_ctrl.kp;
    s->memory.position_control.ki = hfoc->pos_ctrl.ki;
    s->memory.position_control.kd = hfoc->pos_ctrl.kd;
    s->memory.position_control.out_max = hfoc->pos_ctrl.out_max;
    s->memory.position_control.e_deadband = hfoc->pos_ctrl.e_deadband;
    s->memory.position_control.derivative_fc_lpf = hfoc->pos_ctrl.d_fc_lpf;

    s->memory.impedance_control.kp = impedance_get_stiffness(&hfoc->impedance_ctrl);
    s->memory.impedance_control.kd = impedance_get_damping(&hfoc->impedance_ctrl);
    s->memory.impedance_control.max_out = impedance_get_max_out(&hfoc->impedance_ctrl);

    s->memory.field_weakening.kp = hfoc->fw_ctrl.kp;
    s->memory.field_weakening.ki = hfoc->fw_ctrl.ki;
    s->memory.field_weakening.out_min = hfoc->fw_ctrl.out_min;
    s->memory.field_weakening.enable = hfoc->fw_enable;

    s->memory.mtpa.enable = hfoc->mtpa_enable;

    s->memory.current_sens.scale = hfoc->motor.current_sense_gain;
    s->memory.current_sens.ia_offset = hfoc->motor.ia_offset;
    s->memory.current_sens.ib_offset = hfoc->motor.ib_offset;
    s->memory.current_sens.ic_offset = hfoc->motor.ic_offset;

    s->memory.voltage_sens.scale = hfoc->motor.vbus_sense_gain;
    s->memory.voltage_sens.v_offset = hfoc->motor.vbus_sense_offset;
}
