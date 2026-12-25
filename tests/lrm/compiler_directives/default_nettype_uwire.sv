// `default_nettype takes uwire (22.8). An implicit uwire may have one driver.
`default_nettype uwire
module t;
  assign w = 1'b1;
  initial #1 $display("%b", w);
endmodule
