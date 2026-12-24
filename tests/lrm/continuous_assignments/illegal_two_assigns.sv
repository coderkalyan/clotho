// A variable can be driven by only one continuous assignment.
module top;
  logic a, b, v;
  assign v = a; assign v = b;
endmodule
