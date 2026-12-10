// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.linalg.struct;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.HexFormat;
import org.junit.jupiter.api.Test;
import org.wpilib.StructTestBase;
import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.util.Nat;

class MatrixStructTest extends StructTestBase<Matrix<N2, N3>> {
  // Little-endian doubles [1, 2, 3, 4, 5, 6] in row-major order.
  // Keep this fixture in sync with the C++ MatrixStructTest.
  private static final byte[] ROW_MAJOR_STRUCT =
      HexFormat.of()
          .parseHex(
              "000000000000f03f"
                  + "0000000000000040"
                  + "0000000000000840"
                  + "0000000000001040"
                  + "0000000000001440"
                  + "0000000000001840");

  MatrixStructTest() {
    super(
        MatBuilder.fill(Nat.N2(), Nat.N3(), 1.1, 1.2, 1.3, 1.4, 1.5, 1.6),
        Matrix.getStruct(Nat.N2(), Nat.N3()));
  }

  @Override
  public void checkEquals(Matrix<N2, N3> testData, Matrix<N2, N3> data) {
    assertEquals(testData, data);
  }

  @Test
  void testPackRowMajorWireFormat() {
    var struct = Matrix.getStruct(Nat.N2(), Nat.N3());
    var bb = ByteBuffer.allocate(struct.getSize()).order(ByteOrder.LITTLE_ENDIAN);
    struct.pack(bb, MatBuilder.fill(Nat.N2(), Nat.N3(), 1, 2, 3, 4, 5, 6));
    assertArrayEquals(ROW_MAJOR_STRUCT, bb.array());
  }

  @Test
  void testUnpackRowMajorWireFormat() {
    var struct = Matrix.getStruct(Nat.N2(), Nat.N3());
    var bb = ByteBuffer.wrap(ROW_MAJOR_STRUCT).order(ByteOrder.LITTLE_ENDIAN);
    assertEquals(MatBuilder.fill(Nat.N2(), Nat.N3(), 1, 2, 3, 4, 5, 6), struct.unpack(bb));
  }
}
