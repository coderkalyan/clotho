// 6.5: a procedural assignment to a variable connected to an output port.
module drv(output logic o);
  assign o = 1'b1;
endmodule

module top;
  logic v; drv u (v); initial v = 1'b0;
endmodule
