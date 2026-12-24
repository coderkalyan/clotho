// 6.5: a variable connected to the output ports of two instances.
module drv(output logic o);
  assign o = 1'b1;
endmodule

module top;
  logic v; drv u1 (v); drv u2 (v);
endmodule
