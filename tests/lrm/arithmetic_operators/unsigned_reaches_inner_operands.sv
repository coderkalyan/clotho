// 11.8.2: the type of the whole expression is propagated down to its operands,
// so an unsigned operand makes the signed ones in an inner sum zero-extend.
module test;
  logic signed [3:0] m1 = -4'sd1, s0 = 4'sd0;
  logic        [7:0] u0 = 8'd0;
  logic signed [7:0] w0 = 8'sd0;
  logic [7:0] r;
  initial begin
    r = (m1 + s0) + u0;
    $display("unsigned outer operand: %h", r);
    r = (m1 + s0) + w0;
    $display("signed outer operand: %h", r);
  end
endmodule
