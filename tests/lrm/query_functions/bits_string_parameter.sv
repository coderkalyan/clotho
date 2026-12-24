// 20.6.2, 6.20.2: an untyped parameter with a string literal is a vector, whose
// size is constant. A string parameter can be measured at run time.
module top;
  localparam P = "abc";
  localparam string S = "abcd";
  localparam int N = $bits(P);
  initial begin
    $display("untyped, constant %0d", N);
    $display("string, run time %0d", $bits(S));
  end
endmodule
