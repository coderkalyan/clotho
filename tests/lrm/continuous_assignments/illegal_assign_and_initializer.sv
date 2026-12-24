// A variable driven by a continuous assignment has an initializer.
module top;
  logic a;
  logic v = 1'b0; assign v = a;
endmodule
