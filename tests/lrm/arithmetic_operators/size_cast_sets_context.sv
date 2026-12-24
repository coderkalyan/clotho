// 11.6, 6.24.1: a size cast evaluates its operand as if assigned to a vector of
// that size, and hides the size of the expression around it.
module test;
  logic [3:0] a = 4'd15, b = 4'd1;
  logic [7:0] r;
  initial begin
    $display("5'(15 + 1) = %b", 5'(a + b));
    r = 4'((a + b) >> 1);
    $display("4'((15 + 1) >> 1) = %b", r);
  end
endmodule
