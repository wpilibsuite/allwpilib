// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.javacplugin;

import static com.google.testing.compile.CompilationSubject.assertThat;
import static com.google.testing.compile.Compiler.javac;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.javacplugin.CompileTestUtils.JAVA_VERSION_OPTIONS;

import com.google.testing.compile.Compilation;
import com.google.testing.compile.JavaFileObjects;
import org.junit.jupiter.api.Test;

class MaxLengthDetectorTest {
  private record ExpectedError(String value, int limit) {}

  private static Compilation compile(String source) {
    return javac()
        .withOptions(JAVA_VERSION_OPTIONS)
        .compile(JavaFileObjects.forSourceString("wpilib.robot.Example", source));
  }

  private static Compilation compile(String source, String otherSource) {
    return javac()
        .withOptions(JAVA_VERSION_OPTIONS)
        .compile(
            JavaFileObjects.forSourceString("wpilib.robot.Example", source),
            JavaFileObjects.forSourceString("wpilib.robot.Other", otherSource));
  }

  private static void compileAndExpectErrors(String source, ExpectedError... expected) {
    Compilation compilation = compile(source);

    if (expected.length == 0) {
      assertThat(compilation).succeededWithoutWarnings();
      return;
    }

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(expected.length, errors.size());
    var lines = source.lines().toList();
    int nextLine = 0;
    for (int i = 0; i < expected.length; i++) {
      while (nextLine < lines.size() && !lines.get(nextLine).contains("// fails")) {
        nextLine++;
      }
      assertEquals(nextLine + 1, errors.get(i).getLineNumber());
      var error = expected[i];
      assertEquals(
          ("[WPILib] String exceeds maximum length: \"%s\""
                  + " (%d characters) is longer than %d character%s.")
              .formatted(
                  error.value(),
                  error.value().length(),
                  error.limit(),
                  error.limit() == 1 ? "" : "s"),
          errors.get(i).getMessage(null));
      nextLine++;
    }
    assertEquals(
        0,
        lines.subList(nextLine, lines.size()).stream().filter(l -> l.contains("// fails")).count());
  }

  @Test
  void validConstantReferencesAtOrUnderLimit() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String EMPTY = "";
          static final String STATIC = "x";
          static final String EXPRESSION = STATIC + "y";
          final String field = "x";

          static void one(@MaxLength(1) String s) {}

          static void ten(@MaxLength(10) String s) {}

          void test(Other other) {
            final String local = "x";
            one(""); // passes
            one("x"); // passes
            one(EMPTY); // passes
            one(STATIC); // passes
            one(Other.VALUE); // passes
            one(other.field); // passes
            one(field); // passes
            one(this.field); // passes
            one(local); // passes
            ten(EXPRESSION); // passes
            ten("123456789"); // passes
            ten("1234567890"); // passes
          }
        }
        class Other { static final String VALUE = "x"; final String field = "x"; }
        """;
    compileAndExpectErrors(source);
  }

  @Test
  void invalidReferencesByOperandKind() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String STATIC = "ab";
          static final String EXPRESSION = STATIC + "c";
          final String field = "de";

          static void check(@MaxLength(1) String s) {}

          void test(Other other) {
            final String local = "fg";
            check(STATIC); // fails
            check(Example.STATIC); // fails
            check(Other.VALUE); // fails
            check(other.field); // fails
            check(field); // fails
            check(this.field); // fails
            check(local); // fails
            check(EXPRESSION); // fails
            check(Constants.VALUE); // fails
          }
        }

        class Other {
          static final String VALUE = "hi";
          final String field = "lm";
        }

        interface Constants { String VALUE = "jk"; }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("ab", 1),
        new ExpectedError("ab", 1),
        new ExpectedError("hi", 1),
        new ExpectedError("lm", 1),
        new ExpectedError("de", 1),
        new ExpectedError("de", 1),
        new ExpectedError("fg", 1),
        new ExpectedError("abc", 1),
        new ExpectedError("jk", 1));
  }

  @Test
  void unanalyzableValuesAreIgnored() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static String mutableStatic = "long";
          static final int NUMBER = 123;
          String mutableField = "long";
          final String blank;
          final String runtime = System.getProperty("value", "long");

          Example() { blank = "long"; }

          static void check(@MaxLength(1) String s) {}

          static void number(@MaxLength(1) int n) {}

          void test(Other other) {
            String mutableLocal = "long";
            final String runtimeLocal = System.getProperty("value", "long");
            check(mutableStatic); // passes
            check(mutableField); // passes
            check(mutableLocal); // passes
            check(blank); // passes
            check(runtime); // passes
            check(runtimeLocal); // passes
            check(other.runtime); // passes
            check("x".repeat(5)); // passes
            check(null); // passes
            number(123); // passes
            number(NUMBER); // passes
          }
        }
        class Other { final String runtime = System.getProperty("value", "long"); }
        """;
    compileAndExpectErrors(source);
  }

  @Test
  void concatenationOperandCombinations() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String STATIC = "b";
          final String field = "c";

          static void one(@MaxLength(1) String s) {}

          static void three(@MaxLength(3) String s) {}

          void test() {
            final String local = "d";
            one("a" + "a"); // fails
            one("a" + STATIC); // fails
            one("a" + field); // fails
            one("a" + local); // fails
            one(STATIC + "a"); // fails
            one(STATIC + STATIC); // fails
            one(STATIC + field); // fails
            one(STATIC + local); // fails
            one(field + "a"); // fails
            one(field + STATIC); // fails
            one(field + field); // fails
            one(field + local); // fails
            one(local + "a"); // fails
            one(local + STATIC); // fails
            one(local + field); // fails
            one(local + local); // fails
            one(STATIC + ""); // passes
            three("ab" + "c"); // passes
            three("ab" + "cd"); // fails
            three(STATIC + field + local); // passes
            three(STATIC + field + local + "e"); // fails
          }
        }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("aa", 1),
        new ExpectedError("ab", 1),
        new ExpectedError("ac", 1),
        new ExpectedError("ad", 1),
        new ExpectedError("ba", 1),
        new ExpectedError("bb", 1),
        new ExpectedError("bc", 1),
        new ExpectedError("bd", 1),
        new ExpectedError("ca", 1),
        new ExpectedError("cb", 1),
        new ExpectedError("cc", 1),
        new ExpectedError("cd", 1),
        new ExpectedError("da", 1),
        new ExpectedError("db", 1),
        new ExpectedError("dc", 1),
        new ExpectedError("dd", 1),
        new ExpectedError("abcd", 3),
        new ExpectedError("bcde", 3));
  }

  @Test
  void concatenationWithUnknownOperands() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String CONST = "x";
          static final String RUNTIME = System.getProperty("value", "long");
          static String mutable = "long";
          static int mutableInt = 123;

          static void check(@MaxLength(1) String s) {}

          void test() {
            int runtimeInt = System.nanoTime() > 0 ? 10 : 20;
            check(CONST + RUNTIME); // passes
            check(RUNTIME + CONST); // passes
            check(CONST + mutable); // passes
            check(mutable + CONST); // passes
            check(CONST + (CONST + RUNTIME)); // passes
            check((RUNTIME + CONST) + CONST); // passes
            check(CONST + 1); // fails
            check(1 + CONST); // fails
            check("x" + 1); // fails
            check(1 + "x"); // fails
            check("x" + "y" + RUNTIME); // passes
            check(CONST + null); // passes
            check("x" + mutableInt); // passes
            check(mutableInt + "x"); // passes
            check("x" + runtimeInt); // passes
            check(runtimeInt + "x"); // passes
          }
        }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("x1", 1),
        new ExpectedError("1x", 1),
        new ExpectedError("x1", 1),
        new ExpectedError("1x", 1));
  }

  @Test
  void objectAndNullConcatenationAreIgnored() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static void check(@MaxLength(1) String s) {}

          void test() {
            Object object = new Object();
            Object nullObject = null;
            final Object finalNullObject = null;
            Custom custom = new Custom();
            Integer boxedInteger = 123;
            Boolean boxedBoolean = true;

            check("x" + object); // passes
            check(object + "x"); // passes
            check("x" + custom); // passes
            check(custom + "x"); // passes
            check("x" + boxedInteger); // passes
            check(boxedBoolean + "x"); // passes
            check("x" + nullObject); // passes
            check(nullObject + "x"); // passes
            check("x" + finalNullObject); // passes
            check(finalNullObject + "x"); // passes
            check("x" + null); // passes
            check(null + "x"); // passes
            check("x" + (object + "y")); // passes
            check((custom + "x") + "y"); // passes
            check("x" + (nullObject + "y")); // passes
            check((null + "x") + "y"); // passes
            check("x" + 1); // fails
            check(1 + "x"); // fails
          }
        }

        class Custom {
          @Override
          public String toString() {
            return "known at runtime only";
          }
        }
        """;
    compileAndExpectErrors(source, new ExpectedError("x1", 1), new ExpectedError("1x", 1));
  }

  @Test
  void primitiveConcatenationAndNumericExpressions() {
    String source =
        """
        package wpilib.robot;
        import org.wpilib.annotation.MaxLength;
        class Example {
          static final int INT = 12;
          static final long LONG = 34L;
          static final float FLOAT = 1.5f;
          static final double DOUBLE = 2.5;
          static final boolean BOOLEAN = true;
          static final char CHAR = 'z';
          static final byte BYTE = 6;
          static final short SHORT = 7;

          static void check(@MaxLength(1) String s) {}
          static void checkTwo(@MaxLength(2) String s) {}

          static void test() {
            check("x" + 1); // fails
            check(1 + "x"); // fails
            check("x" + true); // fails
            check(false + "x"); // fails
            check("x" + 'z'); // fails
            check('z' + "x"); // fails
            check("x" + INT); // fails
            check("x" + LONG); // fails
            check("x" + FLOAT); // fails
            check("x" + DOUBLE); // fails
            check("x" + BOOLEAN); // fails
            check("x" + CHAR); // fails
            check("x" + BYTE); // fails
            check("x" + SHORT); // fails
            check(INT + "x"); // fails
            check(LONG + "x"); // fails
            check(FLOAT + "x"); // fails
            check(DOUBLE + "x"); // fails
            check(BOOLEAN + "x"); // fails
            check(CHAR + "x"); // fails
            check(BYTE + "x"); // fails
            check(SHORT + "x"); // fails
            check("x" + (1 + 2)); // fails
            check("x" + (1 + 2L)); // fails
            check("x" + (1 + 2.5)); // fails
            check("x" + (1L + 2.5f)); // fails
            check("x" + (1.0f + 2.0)); // fails
            check("x" + ('a' + 'b')); // fails
            check("x" + +1); // fails
            check("x" + -(1)); // fails
            check("x" + (1 + Integer.MAX_VALUE)); // fails
            checkTwo("x" + 1); // passes
            checkTwo("x" + (1 + 2)); // passes
            checkTwo("x" + 12); // fails
          }
        }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("x1", 1),
        new ExpectedError("1x", 1),
        new ExpectedError("xtrue", 1),
        new ExpectedError("falsex", 1),
        new ExpectedError("xz", 1),
        new ExpectedError("zx", 1),
        new ExpectedError("x12", 1),
        new ExpectedError("x34", 1),
        new ExpectedError("x1.5", 1),
        new ExpectedError("x2.5", 1),
        new ExpectedError("xtrue", 1),
        new ExpectedError("xz", 1),
        new ExpectedError("x6", 1),
        new ExpectedError("x7", 1),
        new ExpectedError("12x", 1),
        new ExpectedError("34x", 1),
        new ExpectedError("1.5x", 1),
        new ExpectedError("2.5x", 1),
        new ExpectedError("truex", 1),
        new ExpectedError("zx", 1),
        new ExpectedError("6x", 1),
        new ExpectedError("7x", 1),
        new ExpectedError("x3", 1),
        new ExpectedError("x3", 1),
        new ExpectedError("x3.5", 1),
        new ExpectedError("x3.5", 1),
        new ExpectedError("x3.0", 1),
        new ExpectedError("x195", 1),
        new ExpectedError("x1", 1),
        new ExpectedError("x-1", 1),
        new ExpectedError("x-2147483648", 1),
        new ExpectedError("x12", 2));
  }

  @Test
  void nestedAndParenthesizedExpressions() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String A = "a";
          static final String B = "b";
          static final String C = "c";
          static final String LONG = "long";

          static void check(@MaxLength(3) String s) {}

          void test() {
            check(((LONG))); // fails
            check((A + B) + C); // passes
            check(A + (B + C)); // passes
            check((A) + ("b")); // passes
            check((A + B) + LONG); // fails
            check(A + (B + LONG)); // fails
            check((LONG) + ("b")); // fails
          }
        }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("long", 3),
        new ExpectedError("ablong", 3),
        new ExpectedError("ablong", 3),
        new ExpectedError("longb", 3));
  }

  @Test
  void callContexts() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String LONG = "long";

          Example(@MaxLength(1) String s) {}

          Example() {
            this(LONG); // fails
          }

          static void staticCall(@MaxLength(1) String s) {}

          void instanceCall(@MaxLength(1) String s) {}

          static void varargs(String prefix, @MaxLength(1) String... values) {}

          static void multiple(@MaxLength(1) String first, @MaxLength(3) String second) {}

          static void unannotated(String s) {}

          static void overloaded(int n, String s) {}

          static void overloaded(@MaxLength(1) String s) {}

          void test(Example receiver) {
            staticCall(LONG); // fails
            receiver.instanceCall(LONG); // fails
            varargs("unannotated"); // passes
            varargs("unannotated", "x"); // passes
            varargs("unannotated", LONG); // fails
            varargs("unannotated", "x",
                LONG, // fails
                "y",
                LONG); // fails
            multiple("x", LONG); // fails
            multiple("x", "abc"); // passes
            unannotated(LONG); // passes
            overloaded(1, LONG); // passes
          }
        }
        """;
    compileAndExpectErrors(
        source,
        new ExpectedError("long", 1),
        new ExpectedError("long", 1),
        new ExpectedError("long", 1),
        new ExpectedError("long", 1),
        new ExpectedError("long", 1),
        new ExpectedError("long", 1),
        new ExpectedError("long", 3));
  }

  @Test
  void constructorInvocationChecksArguments() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String LONG = "long";
          Example(@MaxLength(1) String s) {}
          static void test() {
            new Example("x"); // passes
            new Example(LONG); // fails
          }
        }
        """;
    compileAndExpectErrors(source, new ExpectedError("long", 1));
  }

  @Test
  void anonymousClassConstructorInvocationChecksArguments() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String LONG = "long";

          static class Base {
            Base(@MaxLength(1) String s) {}
          }

          static void test() {
            new Base("x") {}; // passes
            new Base(LONG) {}; // fails
            new Base("y") { // passes
              void foo() {}
            };
            new Base(LONG) { // fails
              void foo() {}
            };
          }
        }
        """;
    compileAndExpectErrors(source, new ExpectedError("long", 1), new ExpectedError("long", 1));
  }

  @Test
  void enumConstantBodyConstructorInvocationChecksArguments() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        enum Example {
          A("x") {}, // passes
          B("long") {}, // fails
          C("long"); // fails

          static final String LONG = "long";

          Example(@MaxLength(1) String s) {}
        }
        """;
    compileAndExpectErrors(source, new ExpectedError("long", 1), new ExpectedError("long", 1));
  }

  @Test
  void tooManyArgumentsProduceOnlyJavacError() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static void check(@MaxLength(1) String s) {}

          void test() {
            check("x", "long"); // fails: invalid Java invocation
          }
        }
        """;
    Compilation compilation = compile(source);
    assertThat(compilation).failed();
    assertEquals(1, compilation.errors().size());
    assertTrue(compilation.errors().get(0).getMessage(null).contains("cannot be applied"));
  }

  @Test
  void stringLiteralLessThanConfiguredMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(10) String arg) {
          }

          Example() {
            this("short");
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).succeededWithoutWarnings();
  }

  @Test
  void invalidMaxLengthValuesFailGracefully() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(NOT_RESOLVED) String arg) {}

          Example(@MaxLength(1.0) String arg0, Object x) {}

          Example(@MaxLength("notanint") String arg0, Object x, Object y) {}

          static {
            new Example("");
            new Example("", null);
            new Example("", null, null);
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(3, errors.size());

    var error = errors.get(0);
    assertEquals(
        """
        cannot find symbol
          symbol:   variable NOT_RESOLVED
          location: class wpilib.robot.Example
        """
            .trim(),
        error.getMessage(null));

    error = errors.get(1);
    assertEquals(
        """
        incompatible types: possible lossy conversion from double to int
        """
            .trim(),
        error.getMessage(null));

    error = errors.get(2);
    assertEquals(
        """
        incompatible types: java.lang.String cannot be converted to int
        """
            .trim(),
        error.getMessage(null));
  }

  @Test
  void stringLiteralLongerThanConfiguredMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(1) String arg) {
          }

          Example() {
            this("abcdefghijklmnopqrstuvwxyz1234567890");
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals(
        "[WPILib] String exceeds maximum length: \"abcdefghijklmnopqrstuvwxyz1234567890\""
            + " (36 characters) is longer than 1 character.",
        error.getMessage(null));
  }

  @Test
  void invalidTypeProvided() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(1) String arg) {
          }

          Example() {
            // Fails - passing a double to a String parameter
            // We should get an error reported by the Java compiler,
            // rather than a crash in the MaxLengthDetector plugin.
            this(1.0);
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals(
        "incompatible types: double cannot be converted to java.lang.String",
        error.getMessage(null));
  }

  @Test
  void stringLiteralConcatenationLongerThanConfiguredMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(1) String arg) {
          }

          Example() {
            this("1" + "2");
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals(
        "[WPILib] String exceeds maximum length: \"12\" (2 characters) is longer than 1 character.",
        error.getMessage(null));
  }

  @Test
  void stringConstantLongerThanConfiguredMaxLength() {
    String exampleSource =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String LONG = "abcdefghijklmnopqrstuvwxyz1234567890";
          static final String BOUNDARY = "x";
          static String NON_FINAL = "abcdefghijklmnopqrstuvwxyz1234567890";
          final String NON_STATIC = "abcdefghijklmnopqrstuvwxyz1234567890";
          static final String RUNTIME = System.getProperty("value");

          static void check(@MaxLength(1) String value) {
          }

          static void checkVarargs(@MaxLength(1) String... values) {
          }

          Example() {
            check(LONG);        // fails
            check(Other.LONG);  // fails
            check(BOUNDARY);    // passes
            check((LONG));      // fails
            check(NON_FINAL);   // passes (non-final string can't be statically analyzed)
            check(NON_STATIC);  // fails
            check(RUNTIME);     // passes (runtime string can't be statically analyzed)
            checkVarargs(LONG); // fails
          }
        }
        """;
    String otherSource =
        """
        package wpilib.robot;

        class Other {
          static final String LONG = "abcdefghijklmnopqrstuvwxyz1234567890";
        }
        """;

    Compilation compilation = compile(exampleSource, otherSource);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(5, errors.size());
    int[] expectedLines = {19, 20, 22, 24, 26};
    for (int i = 0; i < errors.size(); i++) {
      var error = errors.get(i);
      assertEquals(expectedLines[i], error.getLineNumber());
      assertEquals(
          "[WPILib] String exceeds maximum length:"
              + " \"abcdefghijklmnopqrstuvwxyz1234567890\" (36 characters)"
              + " is longer than 1 character.",
          error.getMessage(null));
    }
  }

  @Test
  void nonStaticFieldAndLocalStringConstantsLongerThanConfiguredMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          final String FIELD = "ab";
          final String RUNTIME_FIELD = System.getProperty("value");

          static void check(@MaxLength(1) String value) {
          }

          static void checkVarargs(@MaxLength(1) String... values) {
          }

          Example() {
            final String LOCAL = "ab";
            final String BOUNDARY = "x";
            final String RUNTIME_LOCAL = System.getProperty("value");
            String NON_FINAL_LOCAL = "ab";

            check(FIELD);
            check(this.FIELD);
            check(RUNTIME_FIELD);
            check(LOCAL);
            check(BOUNDARY);
            check(RUNTIME_LOCAL);
            check(NON_FINAL_LOCAL);
            check(LOCAL + "x");
            checkVarargs(LOCAL);
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(5, errors.size());
    String[] expectedMessages = {
      "[WPILib] String exceeds maximum length: \"ab\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"ab\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"ab\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"abx\" (3 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"ab\" (2 characters) is longer than 1 character."
    };
    for (int i = 0; i < errors.size(); i++) {
      assertEquals(expectedMessages[i], errors.get(i).getMessage(null));
    }
  }

  @Test
  void stringConstantConcatenationLongerThanConfiguredMaxLength() {
    String exampleSource =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          static final String BOUNDARY = "x";
          static final String RUNTIME = System.getProperty("value");
          static String NON_FINAL = "y";

          static void check(@MaxLength(1) String value) {
          }

          static void checkVarargs(@MaxLength(1) String... values) {
          }

          Example() {
            check(BOUNDARY + "y");
            check(BOUNDARY + BOUNDARY);
            check(Other.BOUNDARY + "y");
            check(BOUNDARY + ("y"));
            check("x" + "y" + BOUNDARY);
            checkVarargs(BOUNDARY + "y");
            check(BOUNDARY + "");
            check(BOUNDARY + RUNTIME);
            check(BOUNDARY + NON_FINAL);
            check(BOUNDARY + 1);
          }
        }
        """;
    String otherSource =
        """
        package wpilib.robot;

        class Other {
          static final String BOUNDARY = "x";
        }
        """;

    Compilation compilation = compile(exampleSource, otherSource);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(7, errors.size());
    String[] expectedMessages = {
      "[WPILib] String exceeds maximum length: \"xy\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"xx\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"xy\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"xy\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"xyx\" (3 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"xy\" (2 characters) is longer than 1 character.",
      "[WPILib] String exceeds maximum length: \"x1\" (2 characters) is longer than 1 character."
    };
    for (int i = 0; i < errors.size(); i++) {
      assertEquals(expectedMessages[i], errors.get(i).getMessage(null));
    }
  }

  @Test
  void stringGenerationLongerThanConfiguredMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(1) String arg) {
          }

          Example() {
            this("x".repeat(2));
          }
        }
        """;

    Compilation compilation = compile(source);

    // Can't detect this
    assertThat(compilation).succeededWithoutWarnings();
  }

  @Test
  void zeroMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(0) String arg) {
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals("[WPILib] @MaxLength value must be >= 1 (was 0).", error.getMessage(null));
  }

  @Test
  void negativeMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          Example(@MaxLength(-123) String arg) {
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals("[WPILib] @MaxLength value must be >= 1 (was -123).", error.getMessage(null));
  }

  @Test
  void constantZeroMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          public static final int CONFIGURED_MAX_LENGTH = 0;

          Example(@MaxLength(CONFIGURED_MAX_LENGTH) String arg) {
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals("[WPILib] @MaxLength value must be >= 1 (was 0).", error.getMessage(null));
  }

  @Test
  void constantNegativeMaxLength() {
    String source =
        """
        package wpilib.robot;

        import org.wpilib.annotation.MaxLength;

        class Example {
          public static final int CONFIGURED_MAX_LENGTH = -3;

          Example(@MaxLength(CONFIGURED_MAX_LENGTH) String arg) {
          }
        }
        """;

    Compilation compilation = compile(source);

    assertThat(compilation).failed();
    var errors = compilation.errors();
    assertEquals(1, errors.size());
    var error = errors.get(0);
    assertEquals("[WPILib] @MaxLength value must be >= 1 (was -3).", error.getMessage(null));
  }
}
