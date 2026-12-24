// 16.4.1, 16.4.2: a change made in the Reactive region still flushes a final deferred
// report, so only the last result of the time step is reported.
module top;
  bit a;
  task clear_a();
    a = 0;
  endtask
  always_comb begin
    a1: assert final (!a) $display("a1 pass"); else $display("a1 fail");
  end
  initial begin
    #1 $display("time 1");
    a = 1;
    a2: assert #0 (0) else clear_a();
    #1 $finish;
  end
endmodule
