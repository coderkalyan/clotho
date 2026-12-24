interface bus (input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
    property p; d; endproperty
  endclocking
endinterface

module top;
  logic clk = 0;
  bus b(clk);
  virtual bus v = b;

  initial assert property (v.cb.p);
endmodule
