// 20.11, 4.4.2.5, 4.4.2.6: an action block runs in the Reactive region, after the attempt of the same
// tick has started: Off leaves that attempt executing, Kill aborts it.
module top;
  bit clk, b, a1_failed, a2_failed;
  bit a = 1;

  a1: assert property (@(posedge clk) a |=> b) else begin
    a1_failed = 1;
    $assertoff(0, top.a1);
  end

  a2: assert property (@(posedge clk) a |=> b) else begin
    a2_failed = 1;
    $assertkill(0, top.a2);
  end

  initial begin
    for (int i = 1; i <= 4; i++) begin
      #5 clk = 1;
      #5 clk = 0;
      $display("tick %0d: off %0d, kill %0d", i, a1_failed, a2_failed);
      a1_failed = 0;
      a2_failed = 0;
    end
  end
endmodule
