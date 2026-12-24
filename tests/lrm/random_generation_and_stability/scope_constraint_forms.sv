// 18.12 (Syntax 18-11), 18.12.1: what follows with is a constraint_block, so
// it takes every form of constraint, not only expressions.
module top;
  int a, b, c, ok;

  initial begin
    ok = std::randomize(a) with { a inside {[3:3], 20}; a < 10; };
    $display("inside: ok=%0d a=%0d", ok, a);
    ok = std::randomize(a, b) with { a == 1; (a == 1) -> (b == 7); };
    $display("implication: ok=%0d b=%0d", ok, b);
    ok = std::randomize(a, b) with { a == 2; if (a == 1) b == 7; else b == 9; };
    $display("if-else: ok=%0d b=%0d", ok, b);
    ok = std::randomize(a, b, c) with {
      a inside {[0:2]}; b inside {[0:2]}; c inside {[0:2]};
      unique {a, b, c};
    };
    $display("unique: ok=%0d sum=%0d", ok, a + b + c);
    ok = std::randomize(a) with { a dist {3 := 1, 4 :/ 2}; a != 3; };
    $display("dist: ok=%0d a=%0d", ok, a);
    ok = std::randomize(a, b) with { solve a before b; a == 4; b == a + 1; };
    $display("solve-before: ok=%0d b=%0d", ok, b);
    ok = std::randomize(a) with { soft a == 3; };
    $display("soft kept: ok=%0d a=%0d", ok, a);
    ok = std::randomize(a) with { soft a == 3; a == 11; };
    $display("soft dropped: ok=%0d a=%0d", ok, a);
  end
endmodule
