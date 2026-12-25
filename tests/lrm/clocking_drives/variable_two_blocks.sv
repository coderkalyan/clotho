// 14.16.2: a variable that is an output of two clocking blocks takes the value
// most recently driven by either. A block assigns only in cycles with a drive.
module t;
  bit clk, j;
  clocking pe @(posedge clk);
    output j;
  endclocking
  clocking ne @(negedge clk);
    output j;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(j) $display("%0d j=%b", $time, j);
  initial begin
    @(pe);
    pe.j <= 1;
    @(ne);
    ne.j <= 0;
    @(pe);
    pe.j <= 1;
  end
endmodule
