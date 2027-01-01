// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNotSame;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.EnumSet;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import org.wpilib.util.WPIUtilJNI;

class ConnectionListenerTest {
  private NetworkTableInstance m_serverInst;
  private NetworkTableInstance m_clientInst;

  @BeforeEach
  void setUp() {
    m_serverInst = NetworkTableInstance.create();
    m_clientInst = NetworkTableInstance.create();
  }

  @AfterEach
  void tearDown() {
    m_clientInst.close();
    m_serverInst.close();
  }

  private void startServer(String address, int port) {
    var serverOptions = new ServerOptions();
    serverOptions.persistFilename = "connectionlistenertest.json";
    serverOptions.listenAddress = address;
    serverOptions.port = port;
    m_serverInst.startServer(serverOptions);
  }

  private void connectClient(String address, int port) throws InterruptedException {
    // The server can report a connection before the client sees it.
    try (var poller = new NetworkTableListenerPoller(m_clientInst)) {
      int handle = poller.addConnectionListener(false);
      m_clientInst.startClient("client");
      m_clientInst.setServer(address, port);
      assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0), "Client did not connect");
      assertTrue(m_clientInst.isConnected());
    }
  }

  @Test
  void testJNI() throws InterruptedException {
    // set up the poller
    int poller = NetworkTablesJNI.createListenerPoller(m_serverInst.getHandle());
    assertNotSame(poller, 0, "bad poller handle");
    int handle =
        NetworkTablesJNI.addListener(
            poller, m_serverInst.getHandle(), EnumSet.of(NetworkTableEvent.Kind.CONNECTION));
    assertNotSame(handle, 0, "bad listener handle");

    // trigger a connect event
    startServer("127.0.0.1", 10020);
    connectClient("127.0.0.1", 10020);

    // get the event
    assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0));
    NetworkTableEvent[] events = NetworkTablesJNI.readListenerQueue(m_serverInst, poller);

    assertNotNull(events);
    assertEquals(1, events.length);
    assertEquals(handle, events[0].listener);
    assertNotNull(events[0].connInfo);
    assertTrue(events[0].is(NetworkTableEvent.Kind.CONNECTED));

    // trigger a disconnect event
    m_clientInst.stopClient();

    // get the event
    assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0));
    events = NetworkTablesJNI.readListenerQueue(m_serverInst, poller);

    assertNotNull(events);
    assertEquals(1, events.length);
    assertEquals(handle, events[0].listener);
    assertTrue(events[0].is(NetworkTableEvent.Kind.DISCONNECTED));
  }

  private static int threadedPort = 10001;

  @ParameterizedTest
  @ValueSource(strings = {"127.0.0.1", "127.0.0.1 ", " 127.0.0.1 "})
  void testThreaded(String address) throws InterruptedException {
    int port = threadedPort++;
    startServer(address, port);
    var events = new LinkedBlockingQueue<NetworkTableEvent>();
    final int handle = m_serverInst.addConnectionListener(false, events::add);

    // trigger a connect event
    connectClient(address, port);

    assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0));
    // Wake the listener thread, then wait for the actual callback. A queue
    // drain can complete on an earlier batch.
    assertTrue(m_serverInst.waitForListenerQueue(30.0));
    NetworkTableEvent connected = events.poll(30, TimeUnit.SECONDS);
    assertNotNull(connected);
    assertEquals(handle, connected.listener);
    assertNotNull(connected.connInfo);
    assertTrue(connected.is(NetworkTableEvent.Kind.CONNECTED));

    m_clientInst.stopClient();
    assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0));
    assertTrue(m_serverInst.waitForListenerQueue(30.0));
    NetworkTableEvent disconnected = events.poll(30, TimeUnit.SECONDS);
    assertNotNull(disconnected);
    assertEquals(handle, disconnected.listener);
    assertNotNull(disconnected.connInfo);
    assertTrue(disconnected.is(NetworkTableEvent.Kind.DISCONNECTED));
    // Finish the batch containing the disconnect before checking for duplicates.
    assertTrue(m_serverInst.waitForListenerQueue(30.0));
    assertTrue(events.isEmpty());
  }
}
