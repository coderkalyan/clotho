// 20.11: a locked expect statement is not affected by PassOff until it is unlocked.
module top;
  bit clk;
  bit v = 1;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  initial begin
    $assertcontrol(1, 16);
    $assertcontrol(7, 16);
    expect (@(posedge clk) v) $display("locked: pass");
    #1;
    $assertcontrol(2, 16);
    $assertcontrol(7, 16);
    expect (@(posedge clk) v) $display("unlocked: pass");
    #1 $display("done");
  end
endmodule
