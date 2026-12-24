// 18.12: with no argument the call changes nothing and reports whether all
// the constraints hold.
module top;
  int a, b, ok;

  initial begin
    a = 1;
    b = 2;
    ok = std::randomize() with { a < b; b == 2; };
    $display("all true: ok=%0d a=%0d b=%0d", ok, a, b);
    ok = std::randomize() with { a < b; b == 3; };
    $display("one false: ok=%0d a=%0d b=%0d", ok, a, b);
    ok = std::randomize();
    $display("no constraint: ok=%0d a=%0d b=%0d", ok, a, b);
  end
endmodule
