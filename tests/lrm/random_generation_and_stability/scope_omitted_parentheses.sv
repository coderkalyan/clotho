// A.8.2, G.5: the parentheses of a scope randomize may be omitted. The call is
// then the one without arguments.
module top;
  int a = 1, b = 2;
  int ok;

  initial begin
    ok = std::randomize with { a < b; };
    $display("constraint true: ok=%0d a=%0d b=%0d", ok, a, b);
    ok = std::randomize with { a > b; };
    $display("constraint false: ok=%0d a=%0d b=%0d", ok, a, b);
    ok = std::randomize;
    $display("no constraint: ok=%0d", ok);
  end
endmodule
