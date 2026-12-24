// 6.6.2, 6.5: a variable output port is a continuous assignment to the net it is connected
// to, so two of them are two drivers of a uwire.
module drv(output logic o);
  assign o = 1'b1;
endmodule

module top;
  uwire u; drv d1 (u); drv d2 (u);
endmodule
