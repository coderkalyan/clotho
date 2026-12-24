// `unconnected_drive pulls bits (22.9), so an unconnected real port keeps its
// default initial value (23.3.3.2).
`unconnected_drive pull1
module leaf(input var real r);
endmodule
`nounconnected_drive
module t;
  leaf u(.r());
  initial #1 $display("%0.1f", u.r);
endmodule
