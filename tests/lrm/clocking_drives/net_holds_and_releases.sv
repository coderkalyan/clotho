// 14.16: a net output is driven continuously from a variable, so a value holds
// through cycles without a drive, until a drive of 'z gives the net back.
module t;
  bit clk;
  wire w;
  pullup (w);
  clocking cb @(posedge clk);
    output w;
  endclocking
  initial repeat (6) #5 clk = !clk;
  initial begin
    @(cb);
    cb.w <= 0;
    #1 $display("driven: %b", w);
    @(cb);
    #1 $display("a cycle later: %b", w);
    @(cb);
    cb.w <= 1'bz;
    #1 $display("released: %b", w);
  end
endmodule
