// 18.12, 18.6.3: when the constraints cannot be met the call returns 0 and
// every argument keeps its value, the unconstrained one included.
module top;
  int a, b, c, ok;

  initial begin
    a = 5;
    b = 6;
    c = 7;
    ok = std::randomize(a, b, c) with { a < b; b < a; };
    $display("ok=%0d a=%0d b=%0d c=%0d", ok, a, b, c);
  end
endmodule
