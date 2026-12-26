#ifndef FOC_CONFIG_H_
#define FOC_CONFIG_H_

/* foc_v2 runs TIM1 center-aligned at 20 kHz (168 MHz / (2 * 4200)) to match
 * the 120R + 4.7nF low-side shunt RC settling window validated on hardware. */
#define BLDC_PWM_FREQ           20000
#define SPEED_CONTROL_CYCLE     5
#define POSITION_CONTROL_CYCLE  10
#define IMPEDANCE_CONTROL_CYCLE 5
#define TRAJECTORY_CYCLE        5

#define FOC_TS                  (1.0f / (float)BLDC_PWM_FREQ)
#define SPEED_TS                (FOC_TS * SPEED_CONTROL_CYCLE)
#define POSITION_TS             (FOC_TS * POSITION_CONTROL_CYCLE)
#define TRAJECTORY_TS           (FOC_TS * TRAJECTORY_CYCLE)

#define MAX_I_SAMPLE            128
#define MAX_SAMPLE_BUFF         1024
#define DEBUG_HFI               0
#define HFI_NEW                 1

/* HFI injection: 2000 Hz gives N = 10 samples/cycle at 20 kHz PWM */
#define HFI_AMP                 2.0f
#define HFI_FREQ                2000.0f
#define HFI_ID_LPF_FC           200.0f
#define HFI_IQ_LPF_FC           200.0f
#define HFI_I_ALPHA_BETA_LPF_FC 200.0f

#define HFI_TO_SMO_THRESHOLD    400.0f
#define SMO_TO_HFI_THRESHOLD    300.0f

/* Polarity detection */
#define PD_V_PULSE              4.0f
#define PD_PULSE_TIME           10
#define PD_WAITING_TIME         20

/* Encoder calibration */
#define CAL_ITERATION           100
#define VD_CAL                  0.6f
#define VQ_CAL                  0.0f

#endif /* FOC_CONFIG_H_ */
