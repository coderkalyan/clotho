// Unpacked dimensions belong to one port; the packed range is inherited.
module m(input wire [3:0] a [0:1], b, c [0:2]);
  initial $display("%0d %0d %0d", $bits(a), $bits(b), $bits(c));
endmodule

module top;
  m u();
endmodule
