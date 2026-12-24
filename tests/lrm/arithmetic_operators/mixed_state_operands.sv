// 11.3.4, 11.4.3, 11.4.8: a 2-state and a 4-state operand of different widths give the same
// values in either order when no bit is x or z.
module test;
  int           two_a  = 17;
  logic [7:0]   four_b = 5;
  logic [7:0]   four_a = 17;
  int           two_b  = 5;
  initial begin
    $display("2-state first %0d %0d %0d %0d %0d", two_a + four_b, two_a - four_b,
             two_a * four_b, two_a / four_b, two_a % four_b);
    $display("4-state first %0d %0d %0d %0d %0d", four_a + two_b, four_a - two_b,
             four_a * two_b, four_a / two_b, four_a % two_b);
    $display("2-state first %0d %0d %0d", two_a & four_b, two_a | four_b, two_a ^ four_b);
    $display("4-state first %0d %0d %0d", four_a & two_b, four_a | two_b, four_a ^ two_b);
  end
endmodule
