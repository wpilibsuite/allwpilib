// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.EnumSource;

class TimeSyncTest {
  private NetworkTableInstance m_inst;

  @BeforeEach
  void setUp() {
    m_inst = NetworkTableInstance.create();
  }

  @AfterEach
  void tearDown() {
    m_inst.close();
  }

  @Test
  void testLocal() {
    var offset = m_inst.getServerTimeOffset();
    assertFalse(offset.isPresent());
    assertEquals(TimeSyncEventData.State.UNSYNCHRONIZED, m_inst.getTimeSyncStatus().state);
  }

  @Test
  void testServer() {
    try (var poller = new NetworkTableListenerPoller(m_inst)) {
      poller.addTimeSyncListener(false);

      var serverOptions = new ServerOptions();
      serverOptions.persistFilename = "timesynctest.json";
      serverOptions.listenAddress = "127.0.0.1";
      serverOptions.port = 10030;
      m_inst.startServer(serverOptions);
      var offset = m_inst.getServerTimeOffset();
      assertTrue(offset.isPresent());
      assertEquals(0L, offset.getAsLong());

      NetworkTableEvent[] events = poller.readQueue();
      assertEquals(1, events.length);
      assertNotNull(events[0].timeSyncData);
      assertTrue(events[0].timeSyncData.valid);
      assertEquals(TimeSyncEventData.State.SERVER, events[0].timeSyncData.state);
      assertEquals(0L, events[0].timeSyncData.sampleAge);
      assertEquals(0L, events[0].timeSyncData.uncertainty);
      assertEquals(0L, events[0].timeSyncData.serverTimeOffset);
      assertEquals(0L, events[0].timeSyncData.rtt2);

      m_inst.stopServer();
      offset = m_inst.getServerTimeOffset();
      assertFalse(offset.isPresent());

      events = poller.readQueue();
      assertEquals(1, events.length);
      assertNotNull(events[0].timeSyncData);
      assertFalse(events[0].timeSyncData.valid);
      assertEquals(TimeSyncEventData.State.UNSYNCHRONIZED, events[0].timeSyncData.state);
    }
  }

  @Test
  void testClient() {
    m_inst.startClient("client", new ClientOptions());
    var offset = m_inst.getServerTimeOffset();
    assertFalse(offset.isPresent());

    m_inst.stopClient();
    offset = m_inst.getServerTimeOffset();
    assertFalse(offset.isPresent());
  }

  @Test
  void testTimeSyncOnly() throws InterruptedException {
    try (var client = NetworkTableInstance.create();
        var poller = new NetworkTableListenerPoller(client)) {
      poller.addTimeSyncListener(false);
      var server = new ServerOptions();
      server.persistFilename = "";
      server.listenAddress = "127.0.0.1";
      server.port = 10046;
      m_inst.startServer(server);
      client.setServer(server.listenAddress, server.port);
      var options = new ClientOptions();
      assertFalse(options.timeSyncOnly);
      options.timeSyncOnly = true;
      client.startClient("clock", options);
      for (int i = 0; i < 100 && client.getServerTimeOffset().isEmpty(); i++) {
        Thread.sleep(50);
      }
      assertEquals(TimeSyncEventData.State.TRACKING, client.getTimeSyncStatus().state);
      assertTrue(client.isConnected());
      assertEquals(0, m_inst.getConnections().length);
      var events = poller.readQueue();
      assertTrue(events.length > 0);
      assertTrue(events[0].timeSyncData.valid);
      client.stopClient();
      assertFalse(client.getServerTimeOffset().isPresent());
    }
  }

  private enum UdpMode {
    ENABLED,
    WEBSOCKET_ONLY,
    DISABLED,
    OCCUPIED
  }

  @ParameterizedTest
  @EnumSource(UdpMode.class)
  void testServerClientProtocolVersionAndValueTimestamps(UdpMode mode)
      throws InterruptedException, IOException {
    boolean udpAvailable = mode == UdpMode.ENABLED;
    var loopback = InetAddress.getByName("127.0.0.1");
    try (var occupied = mode == UdpMode.OCCUPIED ? new DatagramSocket(0, loopback) : null;
        var client = NetworkTableInstance.create();
        var poller = new NetworkTableListenerPoller(client)) {
      poller.addTimeSyncListener(false);
      int port = occupied == null ? 10032 : occupied.getLocalPort();
      var serverOptions = new ServerOptions();
      serverOptions.persistFilename = "";
      serverOptions.listenAddress = " 127.0.0.1 ";
      serverOptions.port = port;
      serverOptions.disableUdpTimeSync = mode == UdpMode.DISABLED;
      m_inst.startServer(serverOptions);
      client.setServer("127.0.0.1", port);
      var clientOptions = new ClientOptions();
      assertEquals(TimeSyncMode.AUTO, clientOptions.timeSyncMode);
      if (mode == UdpMode.ENABLED) {
        clientOptions.timeSyncMode = TimeSyncMode.REQUIRE_UDP;
      } else if (mode == UdpMode.WEBSOCKET_ONLY) {
        clientOptions.timeSyncMode = TimeSyncMode.WEBSOCKET;
      }
      client.startClient("timesync-test", clientOptions);
      for (int i = 0;
          i < 100 && (m_inst.getConnections().length == 0 || !client.isConnected());
          i++) {
        Thread.sleep(50);
      }
      var serverConnections = m_inst.getConnections();
      var clientConnections = client.getConnections();
      assertEquals(1, serverConnections.length);
      assertEquals(1, clientConnections.length);
      if (mode == UdpMode.DISABLED) {
        try (var socket = new DatagramSocket(port, loopback)) {
          assertEquals(port, socket.getLocalPort());
        }
      }
      assertEquals(0x0402, serverConnections[0].protocolVersion);
      assertEquals(0x0402, clientConnections[0].protocolVersion);
      for (int i = 0; i < 100 && client.getServerTimeOffset().isEmpty(); i++) {
        Thread.sleep(50);
      }
      assertTrue(client.getServerTimeOffset().isPresent());
      var status = client.getTimeSyncStatus();
      assertTrue(status.valid);
      assertEquals(
          udpAvailable ? TimeSyncEventData.State.TRACKING : TimeSyncEventData.State.COARSE,
          status.state);
      assertTrue(status.sampleAge >= 0);
      assertTrue(status.uncertainty >= status.rtt2);
      assertTrue(Double.isFinite(status.driftPpm));
      var events = poller.readQueue();
      assertTrue(events.length > 0);
      assertTrue(events[0].is(NetworkTableEvent.Kind.TIME_SYNC));
      assertEquals(status.state, events[0].timeSyncData.state);
      assertTrue(events[0].timeSyncData.valid);
      try (var publisher = m_inst.getIntegerTopic("timestamp-test").publish();
          var subscriber = client.getIntegerTopic("timestamp-test").subscribe(0)) {
        publisher.set(7, 123_456_789);
        m_inst.flush();
        for (int i = 0; i < 100 && subscriber.getAtomic().timestamp == 0; i++) {
          Thread.sleep(50);
        }
        var value = subscriber.getAtomic();
        assertEquals(7, value.value);
        assertEquals(123_456_789, value.serverTime);
      }
    }
  }

  @Test
  void testServerWireTimestampsNanoseconds() throws IOException {
    var serverOptions = new ServerOptions();
    serverOptions.persistFilename = "";
    serverOptions.listenAddress = "127.0.0.1";
    serverOptions.port = 10035;
    m_inst.startServer(serverOptions);
    try (var socket = new DatagramSocket()) {
      socket.setSoTimeout(2000);
      long clientTimeNs = 123_456_789;
      var ping = ByteBuffer.allocate(10).order(ByteOrder.LITTLE_ENDIAN);
      ping.put((byte) 2).put((byte) 1).putLong(clientTimeNs);
      final long before = NetworkTablesJNI.now();
      socket.send(new DatagramPacket(ping.array(), 10, InetAddress.getByName("127.0.0.1"), 10035));
      var response = new DatagramPacket(new byte[27], 27);
      socket.receive(response);
      final long after = NetworkTablesJNI.now();
      assertEquals(26, response.getLength());
      var pong = ByteBuffer.wrap(response.getData()).order(ByteOrder.LITTLE_ENDIAN);
      assertEquals(2, pong.get());
      assertEquals(2, pong.get());
      assertEquals(clientTimeNs, pong.getLong());
      long received = pong.getLong();
      long sent = pong.getLong();
      assertTrue(received >= before);
      assertTrue(sent >= received);
      assertTrue(sent <= after);
    }
  }
}
