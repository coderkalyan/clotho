interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module top;
  virtual bus #(16) v;
  virtual bus #(32) w;
  bit r;

  initial r = (v == w);
endmodule
