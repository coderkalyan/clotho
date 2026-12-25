// The size of a cast can be a parameter or a parenthesized constant; a type parameter is a type.
module top;
  parameter P = 5;
  parameter type T = shortint;
  logic [15:0] x = 16'hFFFF;
  initial begin
    $display("parameter %b", P'(x));
    $display("expression %b", (P + 2)'(x));
    $display("type %0d", T'(x));
  end
endmodule
