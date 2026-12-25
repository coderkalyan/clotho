// `resetall includes the effects of `nounconnected_drive (22.9).
`unconnected_drive pull1
`resetall
module leaf(input a);
endmodule
module t;
  leaf u(.a());
  initial #1 $display("%b", u.a);
endmodule
