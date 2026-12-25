// 11.4.11, 11.8.1: an unsigned arm makes the result unsigned, whichever arm it is
// and whichever is selected. The sign of the condition has no effect.
module t;
  logic signed [3:0] minus1 = -4'sd1, s0 = 4'sd0;
  logic [3:0] u0 = 4'd0;
  logic one = 1'b1, zero = 1'b0;
  int i;
  initial begin
    i = one ? minus1 : u0;
    $display("1 ? signed -1 : unsigned: %0d", i);
    i = zero ? u0 : minus1;
    $display("0 ? unsigned : signed -1: %0d", i);
    i = one ? minus1 : s0;
    $display("unsigned 1 ? signed -1 : signed: %0d", i);
  end
endmodule
