// Under `default_nettype uwire (22.8) an implicit net shall not have two drivers
// (6.6.2).
`default_nettype uwire
module t;
  assign w = 1'b1, w = 1'b0;
endmodule
