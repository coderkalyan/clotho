// Under `default_nettype none a net in a terminal list shall be declared too
// (22.8, 6.10).
`default_nettype none
module t;
  buf b1(n, 1'b1);
endmodule
