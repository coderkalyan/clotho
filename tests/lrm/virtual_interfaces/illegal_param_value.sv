interface bus #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

module top;
  bus #(32) b();
  virtual bus #(16) v;

  initial v = b;
endmodule
