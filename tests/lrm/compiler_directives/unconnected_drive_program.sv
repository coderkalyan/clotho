// `unconnected_drive applies to the input ports of a program too (22.9).
`unconnected_drive pull1
program p(input [1:0] a);
  initial #1 $display("%b", a);
endprogram
module t;
  p u(.a());
endmodule
`nounconnected_drive
