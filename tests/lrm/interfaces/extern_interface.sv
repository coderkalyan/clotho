// 25.3, 25.4, 23.5: (.*) takes parameters and ports from the extern declaration.
extern interface star #(parameter int W = 8)(input logic clk);
extern interface full(input logic clk);

interface star(.*);
  logic [W-1:0] d;
endinterface

interface full(input logic clk);
  logic [2:0] d;
endinterface

module top;
  logic clk = 1;
  star a(.clk(clk));
  star #(12) b(.clk(clk));
  full c(.clk(clk));
  initial begin
    #1 $display("star: bits=%0d clk=%b", $bits(a.d), a.clk);
    $display("star #(12): bits=%0d clk=%b", $bits(b.d), b.clk);
    $display("full: bits=%0d clk=%b", $bits(c.d), c.clk);
  end
endmodule
