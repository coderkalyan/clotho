// Two continuous assignments to part-selects of a variable share bit 2.
module top;
  logic [4:0] v;
  assign v[4:2] = 3'd1; assign v[2:0] = 3'd1;
endmodule
