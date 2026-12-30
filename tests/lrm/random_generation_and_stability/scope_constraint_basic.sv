// 18.12.1, 18.5: the constraint block of std::randomize() takes inside, implication and
// if-else, with a random variable in the condition.
module top;
  int a, b, ok;

  initial begin
    ok = std::randomize(a) with { a inside {[3:3], 20}; a < 10; };
    $display("inside: ok=%0d a=%0d", ok, a);
    ok = std::randomize(a, b) with { a == 1; (a == 1) -> (b == 7); };
    $display("implication: ok=%0d b=%0d", ok, b);
    ok = std::randomize(a, b) with { a == 2; if (a == 1) b == 7; else b == 9; };
    $display("if-else: ok=%0d b=%0d", ok, b);
  end
endmodule
