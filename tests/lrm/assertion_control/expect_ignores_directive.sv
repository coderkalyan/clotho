// 20.11: directive_type is checked only for assertions, so expect statements are affected
// whatever directives are selected.
module top;
  bit clk;
  bit v = 1;

  initial #5 clk = 1;

  initial begin
    $assertcontrol(7, 16, 2);
    expect (@(posedge clk) v) $display("pass");
    #1 $display("done");
  end
endmodule
