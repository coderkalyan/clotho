// 16.4.1: a change made in the Reactive region runs the assertion again after its first
// report has matured, so an observed deferred assertion reports both results.
module top;
  bit a;
  task clear_a();
    a = 0;
  endtask
  always_comb begin
    a1: assert #0 (!a) $display("a1 pass"); else $display("a1 fail");
  end
  initial begin
    #1 $display("time 1");
    a = 1;
    a2: assert #0 (0) else clear_a();
    #1 $finish;
  end
endmodule
