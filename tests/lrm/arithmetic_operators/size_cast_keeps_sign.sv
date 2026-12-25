// 6.24.1, 11.8.1: the result of a size cast has the self-determined sign of its
// operand; the expression around it extends the result, not the operand.
module test;
  logic signed [3:0] m1 = -4'sd1;
  logic        [3:0] u15 = 4'd15;
  logic signed [7:0] s8 = 8'sd8;
  logic        [7:0] u0 = 8'd0, r;
  initial begin
    r = 6'(m1);
    $display("6'(signed -1) = %h", r);
    r = 6'(u15);
    $display("6'(unsigned 15) = %h", r);
    r = 4'(s8);
    $display("4'(signed 8) = %h", r);
    r = 6'(m1) + u0;
    $display("6'(signed -1) + unsigned = %h", r);
  end
endmodule
