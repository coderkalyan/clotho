// A net can be driven through a handle by way of a clocking block. Its driver is
// z until the first drive.
interface bus (input logic clk);
  wire w;
  clocking cb @(posedge clk);
    output w;
  endclocking
endinterface

module top;
  logic clk = 0;
  bus a(clk);
  bus b(clk);
  virtual bus v;

  initial #10 clk = 1;

  initial begin
    v = b;
    #3 v.cb.w <= 1;
    #6 $display("at 9: %b %b", a.w, b.w);
    #2 $display("at 11: %b %b", a.w, b.w);
  end
endmodule
