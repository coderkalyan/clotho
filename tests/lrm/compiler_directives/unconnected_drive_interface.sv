// `unconnected_drive applies to the input ports of an interface too (22.9).
`unconnected_drive pull1
interface bus(input [1:0] a);
endinterface
module t;
  bus b(.a());
  initial #1 $display("%b", b.a);
endmodule
`nounconnected_drive
