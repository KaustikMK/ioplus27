/*
 * Configuration Map Library for OnePlus 12 (waffle)
 * SM8650 / Snapdragon 8 Gen 3
 *
 * This library provides platform-specific configuration data for
 * GPIO, I2C, SPMI, Clock, and PMIC controllers.
 */

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/QcomGpioLib.h>
#include <Library/QcomI2cLib.h>
#include <Library/QcomSpmiLib.h>
#include <Library/QcomClockLib.h>
#include <Library/QcomPmicLib.h>

// ─── GPIO Pin Definitions ────────────────────────────────────────────────

// Volume buttons
#define GPIO_VOL_UP               45
#define GPIO_VOL_DOWN             46

// Power button
#define GPIO_POWER                47

// Alert Slider (3-position)
#define GPIO_ALERT_SLIDER_1       48  // Position 1: Ring
#define GPIO_ALERT_SLIDER_2       49  // Position 2: Vibrate
#define GPIO_ALERT_SLIDER_3       50  // Position 3: Silent

// Display
#define GPIO_DISP_RST             51
#define GPIO_DISP_TE              52

// Touch
#define GPIO_TOUCH_INT            53
#define GPIO_TOUCH_RST            54

// Fingerprint
#define GPIO_FP_INT               55
#define GPIO_FP_RST               56

// USB
#define GPIO_USB_DET              57
#define GPIO_USB_ID               58

// Audio
#define GPIO_AUDIO_INT            59

// Haptic
#define GPIO_HAPTIC_EN            60

// ─── I2C Bus Definitions ────────────────────────────────────────────────

// Touch I2C (Synaptics S3910)
#define I2C_TOUCH_BUS             0
#define I2C_TOUCH_ADDR            0x20

// Audio I2C (NXP TFA9874)
#define I2C_AUDIO_BUS             1
#define I2C_AUDIO_ADDR_LEFT       0x34
#define I2C_AUDIO_ADDR_RIGHT      0x35

// Battery/Fuel Gauge I2C
#define I2C_BATT_BUS              2
#define I2C_BATT_ADDR             0x55

// ─── SPMI Channel Definitions ────────────────────────────────────────────

// PMIC (PM8550B)
#define SPMI_PMIC_CHAN            0
#define SPMI_PMIC_SID             0x02

// ─── Clock Configuration ────────────────────────────────────────────────

// GPU clocks
#define CLK_GPU_GMU               "gcc_gpu_gmu_clk"
#define CLK_GPU_HUB               "gcc_gpu_hub_clk"
#define CLK_GPU_CX                "gcc_gpu_cx_clk"
#define CLK_GPU_GX                "gcc_gpu_gx_clk"

// Display clocks
#define CLK_DISP_PIXEL            "gcc_disp_pixel_clk"
#define CLK_DISP_BYTE             "gcc_disp_byte_clk"
#define CLK_DISP_ESC              "gcc_disp_esc_clk"

// UFS clocks
#define CLK_UFS_PHY               "gcc_ufs_phy_clk"
#define CLK_UFS_AXI               "gcc_ufs_axi_clk"
#define CLK_UFS_UNIPRO            "gcc_ufs_unipro_clk"

// USB clocks
#define CLK_USB30_PRIM            "gcc_usb30_prim_clk"
#define CLK_USB30_SEC             "gcc_usb30_sec_clk"
#define CLK_USB2_BCLK             "gcc_usb2_bclk"
#define CLK_USB2_MOCK_UTMI        "gcc_usb2_mock_utmi_clk"

// ─── PMIC Regulator Definitions ──────────────────────────────────────────

// Display regulators
#define REG_DISP_VDD              "pm8550b_ldo_1"
#define REG_DISP_VCI              "pm8550b_ldo_2"
#define REG_DISP_VDDI             "pm8550b_ldo_3"

// Touch regulator
#define REG_TOUCH_VDD             "pm8550b_ldo_4"

// Audio regulators
#define REG_AUDIO_VDD             "pm8550b_ldo_5"
#define REG_AUDIO_VCI             "pm8550b_ldo_6"

// Haptic regulator
#define REG_HAPTIC_VDD            "pm8550b_ldo_7"

/**
 * Initialize platform GPIO configuration.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
ConfigureGpioPins (
  VOID
  )
{
  EFI_STATUS Status;

  // Volume buttons - input with interrupt
  Status = QcomGpioConfigure (GPIO_VOL_UP, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_VOL_DOWN, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  // Power button - input with interrupt
  Status = QcomGpioConfigure (GPIO_POWER, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  // Alert Slider - 3-position input
  Status = QcomGpioConfigure (GPIO_ALERT_SLIDER_1, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_ALERT_SLIDER_2, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_ALERT_SLIDER_3, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_BOTH);
  if (EFI_ERROR (Status)) return Status;

  // Display reset - output
  Status = QcomGpioConfigure (GPIO_DISP_RST, QCOM_GPIO_DIR_OUTPUT);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_DISP_TE, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_RISING);
  if (EFI_ERROR (Status)) return Status;

  // Touch interrupt and reset
  Status = QcomGpioConfigure (GPIO_TOUCH_INT, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_FALLING);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_TOUCH_RST, QCOM_GPIO_DIR_OUTPUT);
  if (EFI_ERROR (Status)) return Status;

  // Fingerprint
  Status = QcomGpioConfigure (GPIO_FP_INT, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_FALLING);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_FP_RST, QCOM_GPIO_DIR_OUTPUT);
  if (EFI_ERROR (Status)) return Status;

  // USB detection
  Status = QcomGpioConfigure (GPIO_USB_DET, QCOM_GPIO_DIR_INPUT);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomGpioConfigure (GPIO_USB_ID, QCOM_GPIO_DIR_INPUT);
  if (EFI_ERROR (Status)) return Status;

  // Audio interrupt
  Status = QcomGpioConfigure (GPIO_AUDIO_INT, QCOM_GPIO_DIR_INPUT | QCOM_GPIO_INT_FALLING);
  if (EFI_ERROR (Status)) return Status;

  // Haptic enable
  Status = QcomGpioConfigure (GPIO_HAPTIC_EN, QCOM_GPIO_DIR_OUTPUT);
  if (EFI_ERROR (Status)) return Status;

  return EFI_SUCCESS;
}

/**
 * Initialize I2C buses for platform devices.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
ConfigureI2cBuses (
  VOID
  )
{
  EFI_STATUS Status;

  // Touch I2C (Synaptics S3910)
  Status = QcomI2cInit (I2C_TOUCH_BUS, 400000);  // 400 kHz
  if (EFI_ERROR (Status)) return Status;

  // Audio I2C (TFA9874)
  Status = QcomI2cInit (I2C_AUDIO_BUS, 400000);
  if (EFI_ERROR (Status)) return Status;

  // Battery I2C
  Status = QcomI2cInit (I2C_BATT_BUS, 100000);  // 100 kHz
  if (EFI_ERROR (Status)) return Status;

  return EFI_SUCCESS;
}

/**
 * Initialize SPMI for PMIC.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
ConfigurePmic (
  VOID
  )
{
  EFI_STATUS Status;

  // Initialize SPMI
  Status = QcomSpmiInit (SPMI_PMIC_CHAN);
  if (EFI_ERROR (Status)) return Status;

  // Configure PMIC channels
  Status = QcomSpmiChannelConfigure (SPMI_PMIC_CHAN, SPMI_PMIC_SID);
  if (EFI_ERROR (Status)) return Status;

  return EFI_SUCCESS;
}

/**
 * Initialize platform clocks.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
ConfigureClocks (
  VOID
  )
{
  EFI_STATUS Status;

  // GPU clocks
  Status = QcomClockEnable (CLK_GPU_GMU);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_GPU_HUB);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_GPU_CX);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_GPU_GX);
  if (EFI_ERROR (Status)) return Status;

  // Display clocks
  Status = QcomClockEnable (CLK_DISP_PIXEL);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_DISP_BYTE);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_DISP_ESC);
  if (EFI_ERROR (Status)) return Status;

  // UFS clocks
  Status = QcomClockEnable (CLK_UFS_PHY);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_UFS_AXI);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_UFS_UNIPRO);
  if (EFI_ERROR (Status)) return Status;

  // USB clocks
  Status = QcomClockEnable (CLK_USB30_PRIM);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_USB30_SEC);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_USB2_BCLK);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomClockEnable (CLK_USB2_MOCK_UTMI);
  if (EFI_ERROR (Status)) return Status;

  return EFI_SUCCESS;
}

/**
 * Initialize platform PMIC regulators.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
ConfigureRegulators (
  VOID
  )
{
  EFI_STATUS Status;

  // Display regulators
  Status = QcomPmicEnableRegulator (REG_DISP_VDD);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomPmicEnableRegulator (REG_DISP_VCI);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomPmicEnableRegulator (REG_DISP_VDDI);
  if (EFI_ERROR (Status)) return Status;

  // Touch regulator
  Status = QcomPmicEnableRegulator (REG_TOUCH_VDD);
  if (EFI_ERROR (Status)) return Status;

  // Audio regulators
  Status = QcomPmicEnableRegulator (REG_AUDIO_VDD);
  if (EFI_ERROR (Status)) return Status;

  Status = QcomPmicEnableRegulator (REG_AUDIO_VCI);
  if (EFI_ERROR (Status)) return Status;

  // Haptic regulator
  Status = QcomPmicEnableRegulator (REG_HAPTIC_VDD);
  if (EFI_ERROR (Status)) return Status;

  return EFI_SUCCESS;
}

/**
 * Initialize all platform configuration.
 *
 * @return EFI_SUCCESS on success.
 */
EFI_STATUS
EFIAPI
InitializePlatformConfiguration (
  VOID
  )
{
  EFI_STATUS Status;

  DEBUG ((DEBUG_INFO, "Waffle: Initializing platform configuration\n"));

  Status = ConfigureGpioPins ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: GPIO configuration failed: %r\n", Status));
    return Status;
  }

  Status = ConfigureI2cBuses ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: I2C configuration failed: %r\n", Status));
    return Status;
  }

  Status = ConfigurePmic ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: PMIC configuration failed: %r\n", Status));
    return Status;
  }

  Status = ConfigureClocks ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Clock configuration failed: %r\n", Status));
    return Status;
  }

  Status = ConfigureRegulators ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Regulator configuration failed: %r\n", Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "Waffle: Platform configuration complete\n"));
  return EFI_SUCCESS;
}