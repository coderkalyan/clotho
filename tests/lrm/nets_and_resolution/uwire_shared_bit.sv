// 6.6.2: two drivers that share only bit 2 of a uwire.
module top;
  logic [2:0] a;
  logic [1:0] b;
  uwire [3:0] u; assign u[2:0] = a; assign u[3:2] = b;
endmodule
