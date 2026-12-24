// `unconnected_drive pulls only unconnected input ports (22.9): not an input that
// is connected to an undriven net, and not an unconnected inout.
`unconnected_drive pull1
module leaf(input a, inout b);
endmodule
module t;
  wire w;
  leaf u(.a(w), .b());
  initial #1 $display("%b %b", u.a, u.b);
endmodule
`nounconnected_drive
