// A variable driven by a module output has a procedural assignment.
module source(output logic o);
  assign o = 1'b1;
endmodule

module top;
  logic v;
  source s(.o(v)); initial v = 1'b0;
endmodule
