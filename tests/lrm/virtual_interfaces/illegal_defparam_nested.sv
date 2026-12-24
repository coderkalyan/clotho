interface inner #(parameter int W = 8);
  logic [W-1:0] d;
endinterface

interface outer;
  inner sub();
endinterface

module top;
  outer o();
  defparam o.sub.W = 16;
  virtual outer v;

  initial v = o;
endmodule
