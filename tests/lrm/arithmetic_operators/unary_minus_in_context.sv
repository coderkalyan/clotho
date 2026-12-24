// 11.6.1, 11.8.2: the operand of unary minus is extended to the size of the
// context before it is negated.
module test;
  logic signed [3:0] m8 = 4'sb1000;
  logic        [3:0] one = 4'd1;
  logic [7:0] r;
  initial begin
    r = -m8;
    $display("-(-8) = %h", r);
    r = -one;
    $display("-1 = %h", r);
  end
endmodule
