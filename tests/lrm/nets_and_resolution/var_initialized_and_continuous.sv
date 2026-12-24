// 6.5: the initialization in a declaration counts as a procedural assignment.
module top;
  logic a;
  logic v = 1'b0; assign v = a;
endmodule
