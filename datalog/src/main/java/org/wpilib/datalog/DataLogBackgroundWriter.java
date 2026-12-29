// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.datalog;

/**
 * A data log background writer that opens the file and periodically flushes records on a background
 * thread. Construction returns without waiting for the file to open. The file may be renamed using
 * {@link #setFilename(String)}. If the file cannot be opened, the worker retries periodically until
 * {@link #stop()} is called. {@link #flush()} and {@link #resume()} request an immediate retry.
 * {@link #close()} makes one final attempt if still retrying.
 *
 * <p>{@link #flush()} requests an immediate flush. {@link #stop()} stops accepting data records
 * until {@link #resume()} and requests a final flush and close. Both return without waiting for
 * I/O. {@link #close()} waits for pending writes to finish.
 */
public final class DataLogBackgroundWriter extends DataLog {
  /**
   * Construct a new Data Log. The log will be initially created with a temporary filename.
   *
   * @param dir directory to store the log
   * @param filename filename to use; if none provided, a random filename is generated of the form
   *     "wpilog_{}.wpilog"
   * @param period time between automatic flushes to disk, in seconds; this is a time/storage
   *     tradeoff
   * @param extraHeader extra header data
   */
  public DataLogBackgroundWriter(String dir, String filename, double period, String extraHeader) {
    super(DataLogJNI.bgCreate(dir, filename, period, extraHeader));
  }

  /**
   * Construct a new Data Log. The log will be initially created with a temporary filename.
   *
   * @param dir directory to store the log
   * @param filename filename to use; if none provided, a random filename is generated of the form
   *     "wpilog_{}.wpilog"
   * @param period time between automatic flushes to disk, in seconds; this is a time/storage
   *     tradeoff
   */
  public DataLogBackgroundWriter(String dir, String filename, double period) {
    this(dir, filename, period, "");
  }

  /**
   * Construct a new Data Log. The log will be initially created with a temporary filename.
   *
   * @param dir directory to store the log
   * @param filename filename to use; if none provided, a random filename is generated of the form
   *     "wpilog_{}.wpilog"
   */
  public DataLogBackgroundWriter(String dir, String filename) {
    this(dir, filename, 0.25);
  }

  /**
   * Construct a new Data Log. The log will be initially created with a temporary filename.
   *
   * @param dir directory to store the log
   */
  public DataLogBackgroundWriter(String dir) {
    this(dir, "", 0.25);
  }

  /** Construct a new Data Log. The log will be initially created with a temporary filename. */
  public DataLogBackgroundWriter() {
    this("");
  }

  /**
   * Change log filename.
   *
   * @param filename filename
   */
  public void setFilename(String filename) {
    DataLogJNI.bgSetFilename(m_impl, filename);
  }

  /**
   * Requests transfer of the current log file to another directory on the writer thread. Buffered
   * records are flushed before checking the file size. Logging continues in the new directory after
   * a successful copy; the old file is then removed. On failure or if the file exceeds maxSize,
   * logging continues in the original directory. Existing files are never overwritten.
   *
   * <p>Has no effect on stopped logs. A later request replaces any request that has not yet
   * started. Use {@link #getDir()} to check for completion.
   *
   * @param dir existing destination directory (empty means current directory)
   * @param maxSize maximum file size to transfer, in bytes
   * @throws IllegalArgumentException if maxSize is negative
   */
  public void setDir(String dir, long maxSize) {
    if (maxSize < 0) {
      throw new IllegalArgumentException("maxSize must be nonnegative");
    }
    DataLogJNI.bgSetDir(m_impl, dir, maxSize);
  }

  /**
   * Gets the current log directory. Changes only after a successful transfer.
   *
   * @return log directory
   */
  public String getDir() {
    return DataLogJNI.bgGetDir(m_impl);
  }

  /**
   * Resumes appending data records. After {@link #stop()}, requests a new file with the name set
   * since the stop or a random name. Each file starts with the open entries and their schemas. The
   * worker drains and closes the previous file before opening the next one, so records appended
   * after this call may still reach the previous file. Returns without waiting for I/O.
   */
  @Override
  public void resume() {
    DataLogJNI.resume(m_impl);
  }
}
