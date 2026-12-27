// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.linalg.proto;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.io.IOException;
import java.util.HexFormat;
import org.junit.jupiter.api.Test;
import org.wpilib.ProtoTestBase;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.proto.detail.ProtobufMatrix;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.util.Nat;

class MatrixProtoTest extends ProtoTestBase<Matrix<N2, N3>, ProtobufMatrix> {
  // ProtobufMatrix with 2 rows, 3 columns, and packed doubles [1, 2, 3, 4, 5, 6].
  // Keep this fixture in sync with the C++ and Python matrix protobuf tests.
  private static final byte[] ROW_MAJOR_PROTO =
      HexFormat.of()
          .parseHex(
              "080210031a30"
                  + "000000000000f03f"
                  + "0000000000000040"
                  + "0000000000000840"
                  + "0000000000001040"
                  + "0000000000001440"
                  + "0000000000001840");

  MatrixProtoTest() {
    super(
        MatBuilder.fill(Nat.N2(), Nat.N3(), 1.1, 1.2, 1.3, 1.4, 1.5, 1.6),
        Matrix.getProto(Nat.N2(), Nat.N3()));
  }

  @Override
  public void checkEquals(Matrix<N2, N3> testData, Matrix<N2, N3> data) {
    assertEquals(testData, data);
  }

  @Test
  void testPackRowMajorWireFormat() throws IOException {
    var proto = Matrix.getProto(Nat.N2(), Nat.N3());
    var msg = proto.createMessage();
    proto.pack(msg, MatBuilder.fill(Nat.N2(), Nat.N3(), 1, 2, 3, 4, 5, 6));
    // Quickbuf writes unpacked doubles; compare decoded messages to allow both encodings.
    assertEquals(
        ProtobufMatrix.parseFrom(ROW_MAJOR_PROTO), ProtobufMatrix.parseFrom(msg.toByteArray()));
  }

  @Test
  void testUnpackRowMajorWireFormat() throws IOException {
    var proto = Matrix.getProto(Nat.N2(), Nat.N3());
    var msg = ProtobufMatrix.parseFrom(ROW_MAJOR_PROTO);
    assertEquals(MatBuilder.fill(Nat.N2(), Nat.N3(), 1, 2, 3, 4, 5, 6), proto.unpack(msg));
  }
}
