// 25.3, 25.4: an interface header may be non-ANSI, as a module header may.
interface acc(clk, q);
  input clk;
  output [3:0] q;
  logic [3:0] q;
  initial q = 4'd2;
  always @(posedge clk) q = q + 4'd3;
endinterface

module top;
  logic clk = 0;
  wire [3:0] w;
  acc i(clk, w);
  initial begin
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 $display("%0d", w);
  end
endmodule
