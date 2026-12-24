interface bus (input logic clk);
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
  modport mon (input d);
endinterface

module top;
  logic clk = 0;
  bus b(clk);
  virtual bus.mon m = b;

  initial @(m.cb);
endmodule
