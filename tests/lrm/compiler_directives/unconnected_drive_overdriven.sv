// `unconnected_drive only pulls the port (22.9), so a strong driver inside the
// module wins. A tool may warn that an input port is driven (23.3.3.1).
`unconnected_drive pull1
module leaf(input a);
  assign a = 1'b0;
endmodule
`nounconnected_drive
module t;
  leaf u(.a());
  initial #1 $display("%b", u.a);
endmodule
