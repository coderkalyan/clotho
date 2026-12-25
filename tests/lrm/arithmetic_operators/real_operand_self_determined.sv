// 11.8.2: an operand of a real operator that is not real is evaluated as if
// self-determined and only then converted to real.
module test;
  real rzero = 0.0, half = 0.5;
  logic [3:0] a = 4'd15, b = 4'd1;
  int one = 1, two = 2;
  initial begin
    $display("0.0 + (15 + 1) = %0.1f", rzero + (a + b));
    $display("0.5 + 1 / 2 = %0.1f", half + one / two);
  end
endmodule
