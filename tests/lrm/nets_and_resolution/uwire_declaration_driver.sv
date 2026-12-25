// 6.6.2: the assignment in the declaration of a uwire is one of its drivers.
module top;
  logic a, b;
  uwire u = a; assign u = b;
endmodule
