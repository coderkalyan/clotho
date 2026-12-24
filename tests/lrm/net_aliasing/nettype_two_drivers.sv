// Without a resolution function the joined net may not have two drivers.
module top;
  nettype logic [3:0] n_t;
  n_t a, b; assign a = 4'd1; assign b = 4'd1; alias a = b;
endmodule
