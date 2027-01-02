// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.javacplugin;

import com.sun.source.tree.AnnotationTree;
import com.sun.source.tree.AssignmentTree;
import com.sun.source.tree.BinaryTree;
import com.sun.source.tree.ClassTree;
import com.sun.source.tree.CompilationUnitTree;
import com.sun.source.tree.ExpressionStatementTree;
import com.sun.source.tree.ExpressionTree;
import com.sun.source.tree.LiteralTree;
import com.sun.source.tree.MethodInvocationTree;
import com.sun.source.tree.MethodTree;
import com.sun.source.tree.NewClassTree;
import com.sun.source.tree.ParenthesizedTree;
import com.sun.source.tree.Tree;
import com.sun.source.tree.Tree.Kind;
import com.sun.source.tree.UnaryTree;
import com.sun.source.util.JavacTask;
import com.sun.source.util.TaskEvent;
import com.sun.source.util.TaskListener;
import com.sun.source.util.TreePath;
import java.lang.annotation.AnnotationTypeMismatchException;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import javax.lang.model.element.Element;
import javax.lang.model.element.ExecutableElement;
import javax.lang.model.element.TypeElement;
import javax.lang.model.element.VariableElement;
import org.wpilib.annotation.MaxLength;

/**
 * Implements a detector that checks for violations of the {@link MaxLength} annotation and
 * validates the annotation configuration is correct (ie, that the value is a positive integer).
 *
 * <p>This class handles string values that are guaranteed to be constant at compile time, including
 * string literals, references to constant `String` fields or variables, and concatenation of those
 * with each other or other literals like ints and booleans.
 */
public class MaxLengthDetector implements TaskListener {
  private final JavacTask m_task;
  private final Set<CompilationUnitTree> m_visitedCUs = new HashSet<>();

  public MaxLengthDetector(JavacTask task) {
    m_task = task;
  }

  @Override
  public void finished(TaskEvent e) {
    // We override `finished` instead of `started` because we want to run after the
    // ANALYZE attribution phase has completed and assigned types to elements in the AST
    // Track the visited CUs to avoid re-processing the same CU multiple times when we call
    // `Trees.getElement()` on a tree path.
    if (e.getKind() == TaskEvent.Kind.ANALYZE && m_visitedCUs.add(e.getCompilationUnit())) {
      e.getCompilationUnit().accept(new Scanner(e.getCompilationUnit()), null);
    }
  }

  private final class Scanner extends WPILibTreeScanner<Void, Void> {
    Scanner(CompilationUnitTree compilationUnit) {
      super(compilationUnit, MaxLengthDetector.this.m_task);
    }

    @Override
    public Void visitMethodInvocation(MethodInvocationTree node, Void unused) {
      // Find the invoked method to determine parameter annotations
      TreePath selectPath = m_trees.getPath(m_root, node.getMethodSelect());
      Element element = selectPath != null ? m_trees.getElement(selectPath) : null;
      if (element instanceof ExecutableElement method) {
        checkArguments(node.getArguments(), method);
      }

      return super.visitMethodInvocation(node, unused);
    }

    @Override
    public Void visitNewClass(NewClassTree node, Void unused) {
      ExecutableElement method = null;
      if (node.getClassBody() != null) {
        // For anonymous classes (including enum constants with bodies), the resolved constructor is
        // a generated one without the parameter annotations. Check against the superclass
        // constructor targeted by the generated super(...) call instead.
        method = getGeneratedSuperConstructor(node.getClassBody());
      } else {
        TreePath path = m_trees.getPath(m_root, node);
        Element element = path != null ? m_trees.getElement(path) : null;
        if (element instanceof ExecutableElement constructor) {
          method = constructor;
        }
      }

      if (method != null) {
        checkArguments(node.getArguments(), method);
      }

      return super.visitNewClass(node, unused);
    }

    private ExecutableElement getGeneratedSuperConstructor(ClassTree classBody) {
      for (Tree member : classBody.getMembers()) {
        if (member instanceof MethodTree constructor
            && constructor.getName().contentEquals("<init>")
            && constructor.getBody() != null
            && !constructor.getBody().getStatements().isEmpty()
            && constructor.getBody().getStatements().getFirst()
                instanceof ExpressionStatementTree statement
            && statement.getExpression() instanceof MethodInvocationTree superCall) {
          TreePath selectPath = m_trees.getPath(m_root, superCall.getMethodSelect());
          Element element = selectPath != null ? m_trees.getElement(selectPath) : null;
          return element instanceof ExecutableElement superConstructor ? superConstructor : null;
        }
      }
      return null;
    }

    private void checkArguments(List<? extends ExpressionTree> args, ExecutableElement method) {
      List<? extends VariableElement> params = method.getParameters();

      for (int i = 0; i < args.size(); i++) {
        // Determine which parameter this argument maps to (accounting for varargs)
        int paramIndex = i;
        if (!params.isEmpty() && method.isVarArgs()) {
          paramIndex = Math.min(i, params.size() - 1);
        }

        if (paramIndex >= params.size()) {
          continue;
        }

        VariableElement param = params.get(paramIndex);
        var maxLengthAnn = param.getAnnotation(MaxLength.class);
        if (maxLengthAnn == null) {
          continue;
        }

        int maxLength;
        try {
          maxLength = maxLengthAnn.value();
        } catch (AnnotationTypeMismatchException e) {
          // The @MaxLength annotation is malformed (such as referencing an unresolved constant
          // value). Skip this argument; the Java compiler will report an error for the malformed
          // annotation on its own.
          continue;
        }

        // Compute the string value only after verifying @MaxLength annotation is present.
        ExpressionTree argument = args.get(i);
        String string = getStringConstant(argument);
        if (string == null || string.length() <= maxLength) {
          // Skip if we can't compute the string value (such as if a non-string value is passed
          // or if passed a dynamic value from a method call), or if the string's known value is
          // a permissible length.
          continue;
        }

        printError(
            ("String exceeds maximum length: \"%s\""
                    + " (%d characters) is longer than %d character%s.")
                .formatted(string, string.length(), maxLength, maxLength == 1 ? "" : "s"),
            argument,
            null // not suppressible
            );
      }
    }

    /**
     * Returns the string constant value of the given expression, or null if it is not a string
     * value that is known at compile time. String and primitive literals, references to
     * compile-time constant variables, numeric additions, and string concatenation are supported.
     *
     * @param expression The expression to evaluate
     * @return The string constant value of the expression, or null if it is not a string
     */
    private String getStringConstant(ExpressionTree expression) {
      Object value = getConstantValue(expression);
      return value instanceof String string ? string : null;
    }

    private Object getConstantValue(ExpressionTree expression) {
      while (expression instanceof ParenthesizedTree parenthesized) {
        expression = parenthesized.getExpression();
      }

      if (expression instanceof LiteralTree literal) {
        return literal.getValue();
      }

      if (expression instanceof BinaryTree binary && binary.getKind() == Kind.PLUS) {
        Object left = getConstantValue(binary.getLeftOperand());
        Object right = getConstantValue(binary.getRightOperand());
        if (left == null || right == null) {
          return null;
        }

        if (left instanceof String || right instanceof String) {
          return String.valueOf(left) + right;
        }

        return addNumericConstants(left, right);
      }

      if (expression instanceof UnaryTree unary
          && (unary.getKind() == Kind.UNARY_PLUS || unary.getKind() == Kind.UNARY_MINUS)) {
        Object value = getConstantValue(unary.getExpression());
        return value != null ? applyNumericSign(value, unary.getKind() == Kind.UNARY_MINUS) : null;
      }

      TreePath path = m_trees.getPath(m_root, expression);
      if (path == null || !(m_trees.getElement(path) instanceof VariableElement variable)) {
        return null;
      }

      return variable.getConstantValue();
    }

    private static Object addNumericConstants(Object left, Object right) {
      if (!isNumericConstant(left) || !isNumericConstant(right)) {
        return null;
      }

      Number a = toNumber(left);
      Number b = toNumber(right);
      if (a instanceof Double || b instanceof Double) {
        return a.doubleValue() + b.doubleValue();
      }
      if (a instanceof Float || b instanceof Float) {
        return a.floatValue() + b.floatValue();
      }
      if (a instanceof Long || b instanceof Long) {
        return a.longValue() + b.longValue();
      }
      return a.intValue() + b.intValue();
    }

    private static Object applyNumericSign(Object value, boolean negative) {
      if (!isNumericConstant(value)) {
        return null;
      }

      return switch (toNumber(value)) {
        case Double d -> negative ? -d : d;
        case Float f -> negative ? -f : f;
        case Long l -> negative ? -l : l;
        case Number n -> negative ? -n.intValue() : n.intValue();
      };
    }

    private static boolean isNumericConstant(Object value) {
      return value instanceof Number || value instanceof Character;
    }

    // Widens chars to int, matching Java's numeric promotion for arithmetic
    private static Number toNumber(Object value) {
      return value instanceof Character character ? Integer.valueOf(character) : (Number) value;
    }

    // Checks for @MaxLength annotations with invalid configurations (zero or negative lengths)
    @Override
    public Void visitAnnotation(AnnotationTree node, Void unused) {
      // Validate usages of @MaxLength annotation: value must be >= 1
      TreePath annoTypePath = m_trees.getPath(m_root, node.getAnnotationType());
      Element annoElement = annoTypePath != null ? m_trees.getElement(annoTypePath) : null;

      if (!(annoElement instanceof TypeElement typeElem)
          || !"org.wpilib.annotation.MaxLength".contentEquals(typeElem.getQualifiedName())) {
        return super.visitAnnotation(node, unused);
      }

      // Extract the annotation's value, either `value = ...` or the single unnamed argument
      ExpressionTree valueExpr = null;
      for (ExpressionTree arg : node.getArguments()) {
        if (!(arg instanceof AssignmentTree assign)) {
          valueExpr = arg;
          break;
        }
        if ("value".contentEquals(assign.getVariable().toString())) {
          valueExpr = assign.getExpression();
          break;
        }
      }

      if (valueExpr != null
          && getConstantValue(valueExpr) instanceof Integer constValue
          && constValue < 1) {
        // not suppressible
        printError("@MaxLength value must be >= 1 (was " + constValue + ").", valueExpr, null);
      }

      return super.visitAnnotation(node, unused);
    }
  }
}
