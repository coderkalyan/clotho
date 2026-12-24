// 6.5: a procedural part-select that includes a bit assigned continuously.
module top;
  logic a;
  logic [7:0] v; assign v[3] = a; initial v[7:3] = 5'd0;
endmodule
