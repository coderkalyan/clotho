// 14.16.2: each clocking output on a net has its own driver, and the net's type
// resolves them. On this wand, the 0 of ne holds against a later 1 of pe until
// ne drives 'z.
module t;
  bit clk;
  wand w;
  clocking pe @(posedge clk);
    output w;
  endclocking
  clocking ne @(negedge clk);
    output w;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(pe);
    pe.w <= 1;
    #1 $display("pe 1: %b", w);
    @(ne);
    ne.w <= 0;
    #1 $display("ne 0: %b", w);
    @(pe);
    pe.w <= 1;
    #1 $display("pe 1: %b", w);
    @(ne);
    ne.w <= 1'bz;
    #1 $display("ne z: %b", w);
  end
endmodule
