// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

/** Manages simulation callbacks; each object is associated with a callback. */
public class CallbackStore implements AutoCloseable {
  /** <b>Note: This interface is for simulation classes only. It should not be used by teams!</b> */
  @SuppressWarnings("PMD.ImplicitFunctionalInterface")
  protected interface CancelCallbackFunc {
    /**
     * Cancels a callback using the provided index and unique identifier.
     *
     * @param index The index of the resource associated with the callback.
     * @param uid The unique identifier of the callback to cancel.
     */
    void cancel(int index, int uid);
  }

  /** <b>Note: This interface is for simulation classes only. It should not be used by teams!</b> */
  @SuppressWarnings("PMD.ImplicitFunctionalInterface")
  protected interface CancelCallbackChannelFunc {
    /**
     * Cancels a registered callback identified by the provided parameters.
     *
     * @param index the index of the digital I/O channel
     * @param channel the specific channel associated with the callback
     * @param uid the unique identifier for the callback to cancel
     */
    void cancel(int index, int channel, int uid);
  }

  /** <b>Note: This interface is for simulation classes only. It should not be used by teams!</b> */
  @SuppressWarnings("PMD.ImplicitFunctionalInterface")
  protected interface CancelCallbackNoIndexFunc {
    /**
     * Cancels the callback associated with the given unique identifier.
     *
     * @param uid the unique identifier for the callback to be canceled
     */
    void cancel(int uid);
  }

  /**
   * Constructs an empty CallbackStore. This constructor is to allow 3rd party sim providers (eg
   * vendors) to subclass this class (without needing to provide dummy constructing parameters) so
   * that the register methods of their sim classes can return CallbackStores like the builtin sims.
   * <b>Note: It should not be called by teams that are just using sims!</b>
   */
  protected CallbackStore() {
    this.m_cancelType = -1;
    this.m_index = -1;
    this.m_uid = -1;
    this.m_cancelCallback = null;
    this.m_cancelCallbackChannel = null;
  }

  /**
   * <b>Note: This constructor is for simulation classes only. It should not be called by teams!</b>
   *
   * @param index TODO
   * @param uid TODO
   * @param ccf TODO
   */
  protected CallbackStore(int index, int uid, CancelCallbackFunc ccf) {
    this.m_cancelType = NORMAL_CANCEL;
    this.m_index = index;
    this.m_uid = uid;
    this.m_cancelCallback = ccf;
  }

  /**
   * <b>Note: This constructor is for simulation classes only. It should not be called by teams!</b>
   *
   * @param index TODO
   * @param channel TODO
   * @param uid TODO
   * @param ccf TODO
   */
  protected CallbackStore(int index, int channel, int uid, CancelCallbackChannelFunc ccf) {
    this.m_cancelType = CHANNEL_CANCEL;
    this.m_index = index;
    this.m_uid = uid;
    this.m_channel = channel;
    this.m_cancelCallbackChannel = ccf;
  }

  /**
   * <b>Note: This constructor is for simulation classes only. It should not be called by teams!</b>
   *
   * @param uid TODO
   * @param ccf TODO
   */
  protected CallbackStore(int uid, CancelCallbackNoIndexFunc ccf) {
    this.m_cancelType = NO_INDEX_CANCEL;
    this.m_uid = uid;
    this.m_cancelCallbackNoIndex = ccf;
  }

  private int m_index;
  private int m_channel;
  private final int m_uid;
  private CancelCallbackFunc m_cancelCallback;
  private CancelCallbackChannelFunc m_cancelCallbackChannel;
  private CancelCallbackNoIndexFunc m_cancelCallbackNoIndex;
  private static final int ALREADY_CANCELLED = -1;
  private static final int NORMAL_CANCEL = 0;
  private static final int CHANNEL_CANCEL = 1;
  private static final int NO_INDEX_CANCEL = 2;
  private int m_cancelType;

  /**
   * Cancels the callback once. Concurrent or repeated calls return immediately, even while the
   * first call is waiting for other invocations to finish.
   */
  @Override
  public void close() {
    // Native cancellation may wait for another invocation that also calls close().
    // Claim the cancellation here, then release the monitor before calling into JNI.
    int cancelType;
    synchronized (this) {
      cancelType = m_cancelType;
      m_cancelType = ALREADY_CANCELLED;
    }
    switch (cancelType) {
      case ALREADY_CANCELLED -> {
        // Already cancelled so do nothing so that close() is idempotent.
        return;
      }
      case NORMAL_CANCEL -> m_cancelCallback.cancel(m_index, m_uid);
      case CHANNEL_CANCEL -> m_cancelCallbackChannel.cancel(m_index, m_channel, m_uid);
      case NO_INDEX_CANCEL -> m_cancelCallbackNoIndex.cancel(m_uid);
      default -> {
        assert false;
      }
    }
  }
}
