// 6.5: two continuous assignments to one variable.
module top;
  logic a, b;
  logic v; assign v = a; assign v = b;
endmodule
