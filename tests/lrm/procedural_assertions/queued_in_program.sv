// 16.14.6, 4.5: an instance queued by a program, in the Reactive region, matures in the same time step
// and is evaluated there, because its clock ticked in that step.
program p(input var bit clk);
  bit ok = 1;
  initial begin
    @(posedge clk);
    assert property (@(posedge clk) ok) $display("attempt at %0d", $time); else $display("fail");
    #100;
  end
endprogram

module t;
  bit clk;
  p u(.clk(clk));
  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
