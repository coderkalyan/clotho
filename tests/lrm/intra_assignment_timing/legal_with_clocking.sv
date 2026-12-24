// # delays an ordinary variable and ## delays a clocking drive, side by side.
module t;
  bit clk = 0;
  logic [3:0] a, c, d, r = 4'h5;
  default clocking cb @(posedge clk);
    output d;
  endclocking
  initial begin
    cb.d <= ##1 r;
    a <= #2 r;
    c = #2 r;
    #18 $display("%h %h %h", a, c, d);
  end
  initial repeat (8) #2 clk = ~clk;
endmodule
