// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.datalog;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.Timeout;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

class DataLogBackgroundWriterTest {
  @Test
  @Timeout(5)
  void transferPreservesRecords(@TempDir Path root) throws IOException, InterruptedException {
    Path source = Files.createDirectory(root.resolve("source"));
    Path dest = Files.createDirectory(root.resolve("dest"));
    int entry;
    try (var log = new DataLogBackgroundWriter(source.toString(), "test.wpilog", 30.0, "extra")) {
      entry = log.start("integer", "int64", "metadata", 1);
      log.appendInteger(entry, 42, 2);
      log.setDir(dest.toString(), 100000);
      while (!log.getDir().equals(dest.toString())) {
        Thread.sleep(10);
      }
      assertFalse(Files.exists(source.resolve("test.wpilog")));
      log.appendInteger(entry, 43, 3);
      log.setFilename("renamed.wpilog");
    }
    // Memory-mapped files prevent temporary directory cleanup on Windows.
    var reader =
        new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(dest.resolve("renamed.wpilog"))));
    assertTrue(reader.isValid());
    assertEquals("extra", reader.getExtraHeader());
    var records = new ArrayList<DataLogRecord>();
    reader.forEach(records::add);
    var values = new ArrayList<Long>();
    int starts = 0;
    for (var record : records) {
      if (record.isStart()) {
        ++starts;
      }
      if (record.getEntry() == entry) {
        values.add(record.getInteger());
      }
    }
    assertEquals(1, starts);
    assertEquals(List.of(42L, 43L), values);
  }

  @Test
  void queuedRestartsPreserveRecords(@TempDir Path root) throws IOException {
    int entry;
    int finished;
    try (var log = new DataLogBackgroundWriter(root.toString(), "0.wpilog", 30.0)) {
      finished = log.start("finished", "boolean");
      log.finish(finished);
      entry = log.start("value", "int64");
      for (int i = 0; i < 3; i++) {
        if (i > 0) {
          log.setFilename(i + ".wpilog");
          log.resume();
        }
        log.appendInteger(entry, i, 1000);
        log.stop();
        log.appendInteger(entry, -1, 2000);
      }
    }
    var values = new ArrayList<Long>();
    for (int i = 0; i < 3; i++) {
      var reader =
          new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(root.resolve(i + ".wpilog"))));
      assertTrue(reader.isValid());
      var starts = new ArrayList<Integer>();
      for (var record : reader) {
        if (record.isStart()) {
          starts.add(record.getStartData().entry);
        } else if (record.getEntry() == entry) {
          values.add(record.getInteger());
        }
      }
      assertEquals(i == 0 ? List.of(finished, entry) : List.of(entry), starts);
    }
    assertEquals(List.of(0L, 1L, 2L), values);
  }

  @Test
  @Timeout(5)
  void retryUsesLatestMetadataAfterFailedOpen(@TempDir Path root)
      throws IOException, InterruptedException {
    Path dir = root.resolve("missing");
    try (var log = new DataLogBackgroundWriter(dir.toString(), "first.wpilog", 30.0)) {
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      int entry = log.start("value", "int64");
      String metadata = "x".repeat(4096);
      for (int i = 0; i < 512; ++i) {
        log.setMetadata(entry, metadata);
      }
      log.resume();
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      log.setMetadata(entry, "latest");
      log.appendInteger(entry, -1, 1000);
      Files.createDirectory(dir);
      log.setFilename("retry.wpilog");
      log.resume();
      log.setMetadata(entry, "live", 1000);
      log.appendInteger(entry, 42, 2000);
    }
    var reader =
        new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(dir.resolve("retry.wpilog"))));
    assertTrue(reader.isValid());
    var records = new ArrayList<DataLogRecord>();
    reader.forEach(records::add);
    assertEquals(3, records.size());
    assertEquals("latest", records.get(0).getStartData().metadata);
    assertEquals("live", records.get(1).getSetMetadataData().metadata);
    assertEquals(1000, records.get(1).getTimestamp());
    assertEquals(42, records.get(2).getInteger());
  }

  @Test
  @Timeout(5)
  void resumeDrainsRetainedHeader(@TempDir Path root) throws IOException, InterruptedException {
    Path dir = root.resolve("missing");
    Path path = dir.resolve("retry.wpilog");
    // Trigger an automatic flush without filling the entire buffer.
    String header = "h".repeat(600 * 1024);
    try (var log = new DataLogBackgroundWriter(dir.toString(), "first.wpilog", 30.0, header)) {
      log.stop();
      log.resume();
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      Files.createDirectory(dir);
      log.setFilename("retry.wpilog");
      log.resume();
      while (!Files.exists(path) || Files.size(path) < header.length()) {
        Thread.sleep(10);
      }
    }
    var reader = new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(path)));
    assertTrue(reader.isValid());
    assertEquals(header.length(), reader.getExtraHeader().length());
  }

  @ParameterizedTest
  @ValueSource(booleans = {true, false})
  @Timeout(5)
  void flushOrCloseRetriesFailedOpen(boolean flush, @TempDir Path root)
      throws IOException, InterruptedException {
    Path dir = root.resolve("missing");
    Path path = dir.resolve("first.wpilog");
    try (var log = new DataLogBackgroundWriter(dir.toString(), "first.wpilog", 30.0)) {
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      log.addSchema("struct:Test", "structschema", "int32 x");
      Files.createDirectory(dir);
      if (flush) {
        log.flush();
        while (!Files.exists(path) || Files.size(path) <= 12) {
          Thread.sleep(10);
        }
      }
    }
    var reader = new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(path)));
    assertTrue(reader.isValid());
    var records = reader.iterator();
    assertEquals("/.schema/struct:Test", records.next().getStartData().name);
    assertEquals("int32 x", records.next().getString());
    assertFalse(records.hasNext());
  }

  @ParameterizedTest
  @ValueSource(booleans = {false, true})
  @Timeout(5)
  void retriesAutomaticallyWhenDirectoryAppears(boolean overlong, @TempDir Path root)
      throws IOException, InterruptedException {
    Path dir = root.resolve("missing");
    String filename = overlong ? "x".repeat(300) : "first.wpilog";
    try (var log = new DataLogBackgroundWriter(dir.toString(), filename, 0.01)) {
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      int entry = log.start("value", "int64");
      Files.createDirectory(dir);
      while (log.getBufferFreeSpace() == 0) {
        Thread.sleep(10);
      }
      log.appendInteger(entry, 42, 2000);
    }
    Path path;
    try (var files = Files.list(dir)) {
      var logs = files.toList();
      assertEquals(1, logs.size());
      path = logs.get(0);
    }
    if (overlong) {
      assertTrue(path.getFileName().toString().startsWith("wpilog_"));
    } else {
      assertEquals(dir.resolve(filename), path);
    }
    var reader = new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(path)));
    assertTrue(reader.isValid());
    var records = reader.iterator();
    assertEquals("value", records.next().getStartData().name);
    assertEquals(42, records.next().getInteger());
  }

  @Test
  @Timeout(5)
  void transferAfterFailedRetryIncludesBufferedHeader(@TempDir Path root)
      throws IOException, InterruptedException {
    Path source = root.resolve("missing");
    Path dest = Files.createDirectory(root.resolve("dest"));
    Path renamed = source.resolve("renamed.wpilog");
    try (var log = new DataLogBackgroundWriter(source.toString(), "first.wpilog", 30.0, "extra")) {
      while (log.getBufferFreeSpace() != 0) {
        Thread.sleep(10);
      }
      // Let the transfer's retry fail before resuming with a writable directory.
      log.setDir(dest.toString(), 12);
      Thread.sleep(100);
      Files.createDirectory(source);
      log.resume();
      while (!Files.exists(source.resolve("first.wpilog"))) {
        Thread.sleep(10);
      }
      log.setFilename("renamed.wpilog");
      while (!Files.exists(renamed) && !Files.exists(dest.resolve("renamed.wpilog"))) {
        Thread.sleep(10);
      }
    }
    assertFalse(Files.exists(dest.resolve("renamed.wpilog")));
    var reader = new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(renamed)));
    assertTrue(reader.isValid());
    assertEquals("extra", reader.getExtraHeader());
  }

  @Test
  @Timeout(5)
  void rotationNumberAfterRetry(@TempDir Path root) throws IOException, InterruptedException {
    Path dir = Files.createDirectory(root.resolve("logs"));
    Path first = dir.resolve("Event_Q123.wpilog");
    Path second = dir.resolve("Event_Q123.2.wpilog");
    Path third = dir.resolve("Event_Q123.3.wpilog");
    try (var log = new DataLogBackgroundWriter(dir.toString(), "Event_Q123.wpilog", 30.0)) {
      while (!Files.exists(first)) {
        Thread.sleep(10);
      }
      Files.move(first, root.resolve("first.wpilog"));
      Files.move(dir, root.resolve("away"));
      // Trigger the periodic deletion check while the directory is unavailable.
      while (log.getBufferFreeSpace() != 0) {
        log.flush();
        Thread.sleep(10);
      }
      Files.createDirectory(dir);
      log.resume();
      while (!Files.exists(second)) {
        Thread.sleep(10);
      }
      Files.move(second, root.resolve("second.wpilog"));
      while (!Files.exists(third)) {
        log.flush();
        Thread.sleep(10);
      }
    }
    assertFalse(Files.exists(dir.resolve("Event_Q123.2.2.wpilog")));
    assertTrue(new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(third))).isValid());
  }

  @Test
  void transferSizeLimit(@TempDir Path root) throws IOException {
    Path dest = Files.createDirectory(root.resolve("dest"));
    try (var log = new DataLogBackgroundWriter(root.toString(), "test.wpilog", 30.0)) {
      int entry = log.start("integer", "int64", "", 1);
      log.appendInteger(entry, 42, 2);
      assertThrows(IllegalArgumentException.class, () -> log.setDir(dest.toString(), -1));
      log.setDir(dest.toString(), 12);
    }
    var reader =
        new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(root.resolve("test.wpilog"))));
    assertTrue(reader.isValid());
    assertFalse(Files.exists(dest.resolve("test.wpilog")));
  }
}
