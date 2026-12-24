// 11.8.2, 11.4.3: an unsigned operand elsewhere in the expression makes the
// base of a power unsigned, but not the self-determined exponent.
module test;
  logic signed [3:0] m1 = 4'shf;
  logic signed [1:0] em1 = -2'sd1;
  logic signed [2:0] e3 = 3'sd3;
  logic        [7:0] u0 = 8'd0;
  initial begin
    $display("(m1 ** -1) + u0 = %h", (m1 ** em1) + u0);
    $display("(m1 ** 3) + u0 = %h", (m1 ** e3) + u0);
  end
endmodule
