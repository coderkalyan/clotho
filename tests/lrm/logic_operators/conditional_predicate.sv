// 11.4.11: the condition is true if its whole value is nonzero, and it may be real.
module t;
  logic [1:0] two = 2'b10, zero = 2'b00;
  real quarter = 0.25, rzero = 0.0;
  logic [7:0] a = 8'd11, b = 8'd22;
  initial begin
    $display("10: %0d", two ? a : b);
    $display("00: %0d", zero ? a : b);
    $display("0.25: %0d", quarter ? a : b);
    $display("0.0: %0d", rzero ? a : b);
  end
endmodule
