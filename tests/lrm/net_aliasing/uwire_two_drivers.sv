// Aliased uwire nets are one net, which may not have a driver on each name.
module top;
  uwire a, b; assign a = 1'b1; assign b = 1'b1; alias a = b;
endmodule
