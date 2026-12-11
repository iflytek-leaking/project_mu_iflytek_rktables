/** @file
  ADC keys (SARADC volume buttons) driver for the iFlytek SU30 Pro tablet.

  The board has no usable touchscreen under UEFI, so the two volume buttons
  are the only physical input available for navigating the boot menu and the
  setup application.

  Hardware facts, taken from the vendor device tree
  (rk3588s-tablet-su30pro-v11.dtsi, "adc-keys" node):

    - SARADC channel 1, 12-bit, 1.8 V reference
    - keyup-threshold          = 1800000 uV  (= full scale, raw 4095)
    - volume-up   press-threshold =  17000 uV (raw ~39)
    - volume-down press-threshold = 417000 uV (raw ~949)
    - poll-interval            = 100 ms (shortened to 50 ms here)

  Decision logic follows the vendor "adc-keys" input driver: a sample at or
  above keyup-threshold means "no key"; otherwise the button whose press
  threshold is closest to the measured voltage wins (nearest neighbour).

  Key reporting policy: **edge triggered**.  A key is reported exactly once
  when it becomes stable, and is not repeated while it is held down.  Menu
  navigation wants discrete up/down events, not auto-repeat, and this also
  keeps the single slot input queue from overflowing when a button sticks.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Uefi.h>

#include <Library/DebugLib.h>
#include <Library/SaradcLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/DevicePath.h>
#include <Protocol/SimpleTextIn.h>

//
// SARADC wiring of the board.
//
#define ADC_KEYS_SARADC_CHANNEL  1

#define ADC_KEYS_ADC_RESOLUTION_BITS  12
#define ADC_KEYS_ADC_FULL_SCALE       ((1U << ADC_KEYS_ADC_RESOLUTION_BITS) - 1)
#define ADC_KEYS_ADC_REFERENCE_UV     1800000U

//
// Thresholds from the device tree, in microvolts.
//
#define ADC_KEYS_KEYUP_THRESHOLD_UV        1800000U
#define ADC_KEYS_VOLUME_UP_THRESHOLD_UV      17000U
#define ADC_KEYS_VOLUME_DOWN_THRESHOLD_UV   417000U

//
// keyup-threshold is the full ADC scale, so a released key is expected to
// read 4095 exactly.  Real hardware shows a few LSB of noise below that,
// which without a margin would be classified as a volume-down press (both
// press thresholds are far lower).  20 mV (~45 LSB) is well above the noise
// floor and still 1.7 V away from the closest press threshold.
//
#define ADC_KEYS_KEYUP_MARGIN_UV  20000U

//
// One EFI timer tick is 100 ns.
//
#define ADC_KEYS_POLL_INTERVAL_MS  50
#define ADC_KEYS_100NS_PER_MS      10000ULL

//
// Two consecutive samples (2 x 50 ms = 100 ms) must agree before a state
// change is accepted; this matches the vendor poll interval and rejects
// single-sample glitches from the SARADC.
//
#define ADC_KEYS_DEBOUNCE_SAMPLES  2

#define ADC_KEYS_QUEUE_SIZE         8
#define ADC_KEYS_ERROR_LOG_INTERVAL 128

//
// Long-press: volume-down held for this many poll ticks (50 ms each) emits a
// single SCAN_SUSPEND keystroke.  simple-init (uefi_keyboard.c) maps
// SCAN_SUSPEND to LV_KEY_ENTER, which gives these tablets a "confirm" action
// even though the only physical keys are the two volume buttons and there is
// no power/ENTER key wired into UEFI.
//
#define ADC_KEYS_LONG_PRESS_TICKS   60U  // 60 x 50 ms = 3 s

//
// Internal key identifiers.  UINTN so that they can be compared against the
// debounce state without casts.
//
#define ADC_KEYS_KEY_NONE         0U
#define ADC_KEYS_KEY_VOLUME_UP    1U
#define ADC_KEYS_KEY_VOLUME_DOWN  2U

//
// Device path of the virtual keyboard.  A device path is required: the
// ConPlatform/ConSplitter pair only binds handles that carry
// EFI_DEVICE_PATH_PROTOCOL, and it is ConSplitter that feeds the boot
// manager's ConsoleIn.
//
#define ADC_KEYS_DEVICE_PATH_GUID \
  { 0x2b8a67d4, 0x4366, 0x4090, { 0xae, 0x34, 0x6f, 0x42, 0xbd, 0x1d, 0x42, 0xc6 } }

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH        Vendor;
  EFI_DEVICE_PATH_PROTOCOL  End;
} ADC_KEYS_DEVICE_PATH;
#pragma pack()

STATIC ADC_KEYS_DEVICE_PATH  mDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8)
      }
    },
    ADC_KEYS_DEVICE_PATH_GUID
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL)),
      0
    }
  }
};

STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL  mSimpleTextIn;
STATIC EFI_EVENT                       mPollTimer;

//
// Single producer (poll timer, TPL_CALLBACK) / single consumer
// (ReadKeyStroke, TPL_NOTIFY) ring buffer.
//
STATIC EFI_INPUT_KEY  mKeyQueue[ADC_KEYS_QUEUE_SIZE];
STATIC UINTN          mQueueHead;
STATIC UINTN          mQueueTail;
STATIC UINTN          mQueueCount;

//
// Debounce state.
//
STATIC UINTN  mStableKey;
STATIC UINTN  mCandidateKey;
STATIC UINTN  mCandidateCount;

//
// Long-press state (volume-down -> SCAN_SUSPEND).  mLongPressTicks counts
// poll ticks the stable key has been held; mLongPressSent makes the
// SCAN_SUSPEND a one-shot per physical press.
//
STATIC UINTN   mLongPressTicks;
STATIC BOOLEAN mLongPressSent;

STATIC UINT32  mAdcErrorCount;

/**
  Convert a raw 12-bit SARADC sample to microvolts.

  @param[in] RawData  Raw sample as returned by SaradcReadChannel().

  @return Sample voltage in microvolts.
**/
STATIC
UINT32
AdcKeysRawToMicroVolts (
  IN UINT32  RawData
  )
{
  //
  // 4095 * 1800000 does not fit in 32 bits.
  //
  return (UINT32)(((UINT64)RawData * ADC_KEYS_ADC_REFERENCE_UV) / ADC_KEYS_ADC_FULL_SCALE);
}

/**
  Map a sample voltage to one of the two buttons, or to "no key".

  A sample at or above keyup-threshold is treated as released.  Otherwise the
  button with the nearest press threshold is selected, mirroring the vendor
  adc-keys driver.

  @param[in] MicroVolts  Sample voltage in microvolts.

  @return ADC_KEYS_KEY_NONE, ADC_KEYS_KEY_VOLUME_UP or ADC_KEYS_KEY_VOLUME_DOWN.
**/
STATIC
UINTN
AdcKeysClassify (
  IN UINT32  MicroVolts
  )
{
  UINT32  UpDistance;
  UINT32  DownDistance;

  if (MicroVolts + ADC_KEYS_KEYUP_MARGIN_UV >= ADC_KEYS_KEYUP_THRESHOLD_UV) {
    return ADC_KEYS_KEY_NONE;
  }

  UpDistance = (MicroVolts > ADC_KEYS_VOLUME_UP_THRESHOLD_UV) ?
               (MicroVolts - ADC_KEYS_VOLUME_UP_THRESHOLD_UV) :
               (ADC_KEYS_VOLUME_UP_THRESHOLD_UV - MicroVolts);

  DownDistance = (MicroVolts > ADC_KEYS_VOLUME_DOWN_THRESHOLD_UV) ?
                 (MicroVolts - ADC_KEYS_VOLUME_DOWN_THRESHOLD_UV) :
                 (ADC_KEYS_VOLUME_DOWN_THRESHOLD_UV - MicroVolts);

  if (UpDistance <= DownDistance) {
    return ADC_KEYS_KEY_VOLUME_UP;
  }

  return ADC_KEYS_KEY_VOLUME_DOWN;
}

/**
  Append one key to the input queue.

  Must be called at TPL_CALLBACK or higher; the queue is only drained at
  TPL_NOTIFY, so the two never run concurrently.

  @param[in] Key  Key to queue.
**/
STATIC
VOID
AdcKeysEnqueue (
  IN EFI_INPUT_KEY  *Key
  )
{
  if (mQueueCount == ADC_KEYS_QUEUE_SIZE) {
    //
    // Cannot happen with edge triggered reporting unless the consumer stops
    // polling; drop the newest event rather than corrupting the ring.
    //
    DEBUG ((DEBUG_WARN, "%a: input queue full, dropping key\n", __func__));
    return;
  }

  mKeyQueue[mQueueTail] = *Key;
  mQueueTail            = (mQueueTail + 1) % ADC_KEYS_QUEUE_SIZE;
  mQueueCount++;
}

/**
  Feed one debounced sample into the state machine.

  A state change is accepted only after ADC_KEYS_DEBOUNCE_SAMPLES identical
  consecutive samples, and only a transition into a pressed state is
  reported (release transitions are silent).  A held key therefore produces
  exactly one EFI_INPUT_KEY.

  @param[in] Sample  ADC_KEYS_KEY_NONE or one of the button identifiers.
**/
STATIC
VOID
AdcKeysUpdateState (
  IN UINTN  Sample
  )
{
  EFI_INPUT_KEY  Key;

  if (Sample == mStableKey) {
    mCandidateKey   = ADC_KEYS_KEY_NONE;
    mCandidateCount = 0;

    //
    // Key held: accumulate long-press ticks for the volume-down confirm
    // gesture.  The edge-triggered press above has already been reported;
    // this only fires once per press (mLongPressSent).
    //
    if ((Sample == ADC_KEYS_KEY_VOLUME_DOWN) && !mLongPressSent) {
      EFI_INPUT_KEY  LongPressKey;

      if (++mLongPressTicks < ADC_KEYS_LONG_PRESS_TICKS) {
        return;
      }

      mLongPressSent = TRUE;
      LongPressKey.ScanCode    = SCAN_SUSPEND;
      LongPressKey.UnicodeChar = CHAR_NULL;
      AdcKeysEnqueue (&LongPressKey);

      if (mSimpleTextIn.WaitForKey != NULL) {
        gBS->SignalEvent (mSimpleTextIn.WaitForKey);
      }

      DEBUG ((
        DEBUG_INFO,
        "%a: volume-down long press, SCAN_SUSPEND queued\n",
        __func__
        ));
    }

    return;
  }

  if (Sample == mCandidateKey) {
    mCandidateCount++;
  } else {
    mCandidateKey   = Sample;
    mCandidateCount = 1;
  }

  if (mCandidateCount < ADC_KEYS_DEBOUNCE_SAMPLES) {
    return;
  }

  mStableKey      = Sample;
  mCandidateKey   = ADC_KEYS_KEY_NONE;
  mCandidateCount = 0;
  mLongPressTicks = 0;
  mLongPressSent  = FALSE;

  if (Sample == ADC_KEYS_KEY_NONE) {
    return;
  }

  Key.ScanCode    = (Sample == ADC_KEYS_KEY_VOLUME_UP) ? SCAN_UP : SCAN_DOWN;
  Key.UnicodeChar = CHAR_NULL;
  AdcKeysEnqueue (&Key);

  //
  // Wake up consumers blocked in WaitForEvent() on WaitForKey.  For an
  // EVT_NOTIFY_WAIT event this only sets the signaled state; the notify
  // function above still decides when CheckEvent() reports it.
  //
  if (mSimpleTextIn.WaitForKey != NULL) {
    gBS->SignalEvent (mSimpleTextIn.WaitForKey);
  }
}

/**
  Periodic SARADC sampling callback.

  Runs at TPL_CALLBACK every ADC_KEYS_POLL_INTERVAL_MS.  A failed conversion
  is not retried here: SaradcReadChannel() already gives up after its own
  100 ms timeout, and retrying would stall the timer dispatch for longer
  than one polling period.

  @param[in] Event    Timer event (unused).
  @param[in] Context  Not used.
**/
STATIC
VOID
EFIAPI
AdcKeysPollHandler (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  UINT32      RawData;
  UINT32      MicroVolts;

  Status = SaradcReadChannel (ADC_KEYS_SARADC_CHANNEL, &RawData);
  if (RETURN_ERROR (Status)) {
    //
    // Keep the previous debounce state; logging is rate limited so that a
    // dead ADC cannot flood the debug log at 20 messages per second.
    //
    if ((mAdcErrorCount % ADC_KEYS_ERROR_LOG_INTERVAL) == 0) {
      DEBUG ((
        DEBUG_WARN,
        "%a: SaradcReadChannel (%d) failed: %r, %d consecutive errors\n",
        __func__,
        ADC_KEYS_SARADC_CHANNEL,
        Status,
        mAdcErrorCount
        ));
    }

    mAdcErrorCount++;
    return;
  }

  mAdcErrorCount = 0;
  MicroVolts     = AdcKeysRawToMicroVolts (RawData);
  AdcKeysUpdateState (AdcKeysClassify (MicroVolts));
}

/**
  WaitForKey notification function.

  WaitForKey is an EVT_NOTIFY_WAIT event: the notification runs at
  TPL_NOTIFY whenever CheckEvent()/WaitForEvent() is used to test it.  The
  key press path signals the event directly; this hook covers consumers that
  only ever call CheckEvent().

  @param[in] Event    The WaitForKey event.
  @param[in] Context  Not used.
**/
STATIC
VOID
EFIAPI
AdcKeysWaitForKey (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mQueueCount != 0) {
    gBS->SignalEvent (Event);
  }
}

/**
  Resets the input device and discards any queued keystroke.

  @param[in] This                  Protocol instance pointer.
  @param[in] ExtendedVerification  Ignored; there are no diagnostics to run.

  @retval EFI_SUCCESS  The device was reset.
**/
STATIC
EFI_STATUS
EFIAPI
AdcKeysReset (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         ExtendedVerification
  )
{
  EFI_TPL  OldTpl;

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);

  mQueueHead      = 0;
  mQueueTail      = 0;
  mQueueCount     = 0;
  mStableKey      = ADC_KEYS_KEY_NONE;
  mCandidateKey   = ADC_KEYS_KEY_NONE;
  mCandidateCount = 0;
  mLongPressTicks = 0;
  mLongPressSent  = FALSE;

  gBS->RestoreTPL (OldTpl);

  return EFI_SUCCESS;
}

/**
  Reads the next keystroke from the ADC key queue.

  @param[in]  This  Protocol instance pointer.
  @param[out] Key   Buffer that receives the keystroke.

  @retval EFI_SUCCESS      A keystroke was returned.
  @retval EFI_NOT_READY    No keystroke is pending.
  @retval EFI_INVALID_PARAMETER  Key is NULL.
**/
STATIC
EFI_STATUS
EFIAPI
AdcKeysReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_TPL  OldTpl;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  OldTpl = gBS->RaiseTPL (TPL_NOTIFY);

  if (mQueueCount == 0) {
    gBS->RestoreTPL (OldTpl);
    return EFI_NOT_READY;
  }

  *Key       = mKeyQueue[mQueueHead];
  mQueueHead = (mQueueHead + 1) % ADC_KEYS_QUEUE_SIZE;
  mQueueCount--;

  gBS->RestoreTPL (OldTpl);

  return EFI_SUCCESS;
}

/**
  Driver entry point: create the polling timer, the WaitForKey event and
  publish EFI_SIMPLE_TEXT_INPUT_PROTOCOL.

  @param[in] ImageHandle  Image handle of this driver.
  @param[in] SystemTable  Pointer to the EFI system table.

  @retval EFI_SUCCESS  Protocol installed and polling started.
  @retval Others       Installation failed; nothing is left installed.
**/
EFI_STATUS
EFIAPI
AdcKeysDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;

  mSimpleTextIn.Reset         = AdcKeysReset;
  mSimpleTextIn.ReadKeyStroke = AdcKeysReadKeyStroke;
  mSimpleTextIn.WaitForKey    = NULL;

  mQueueHead      = 0;
  mQueueTail      = 0;
  mQueueCount     = 0;
  mStableKey      = ADC_KEYS_KEY_NONE;
  mCandidateKey   = ADC_KEYS_KEY_NONE;
  mCandidateCount = 0;
  mLongPressTicks = 0;
  mLongPressSent  = FALSE;
  mAdcErrorCount  = 0;

  Status = gBS->CreateEvent (
                  EVT_NOTIFY_WAIT,
                  TPL_NOTIFY,
                  AdcKeysWaitForKey,
                  NULL,
                  &mSimpleTextIn.WaitForKey
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: CreateEvent (WaitForKey) failed: %r\n",
      __func__,
      Status
      ));
    return Status;
  }

  Status = gBS->CreateEvent (
                  EVT_TIMER | EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  AdcKeysPollHandler,
                  NULL,
                  &mPollTimer
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: CreateEvent (poll timer) failed: %r\n", __func__, Status));
    gBS->CloseEvent (mSimpleTextIn.WaitForKey);
    return Status;
  }

  Status = gBS->SetTimer (
                  mPollTimer,
                  TimerPeriodic,
                  (UINT64)ADC_KEYS_POLL_INTERVAL_MS * ADC_KEYS_100NS_PER_MS
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: SetTimer failed: %r\n", __func__, Status));
    gBS->CloseEvent (mPollTimer);
    gBS->CloseEvent (mSimpleTextIn.WaitForKey);
    return Status;
  }

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiDevicePathProtocolGuid,
                  &mDevicePath,
                  &gEfiSimpleTextInProtocolGuid,
                  &mSimpleTextIn,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: InstallMultipleProtocolInterfaces failed: %r\n", __func__, Status));
    gBS->SetTimer (mPollTimer, TimerCancel, 0);
    gBS->CloseEvent (mPollTimer);
    gBS->CloseEvent (mSimpleTextIn.WaitForKey);
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "%a: SARADC channel %d, poll %d ms, keyup %d uV, up %d uV, down %d uV\n",
    __func__,
    ADC_KEYS_SARADC_CHANNEL,
    ADC_KEYS_POLL_INTERVAL_MS,
    ADC_KEYS_KEYUP_THRESHOLD_UV,
    ADC_KEYS_VOLUME_UP_THRESHOLD_UV,
    ADC_KEYS_VOLUME_DOWN_THRESHOLD_UV
    ));

  return EFI_SUCCESS;
}
