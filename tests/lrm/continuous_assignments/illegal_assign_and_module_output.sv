// A variable driven by a module output has a continuous assignment too.
module source(output logic o);
  assign o = 1'b1;
endmodule

module top;
  logic a, v;
  source s(.o(v)); assign v = a;
endmodule
