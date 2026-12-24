// 16.4.1, 16.4.4, 16.4.5: each instance has its own process and its own reports. All five
// fail at time 1; then instances 2, 3 and 4 each cancel their own report.
module leaf #(parameter int K = 0) ();
  int stored;
  bit go, tick;
  task store();
    stored = K;
  endtask
  always @(go) begin : b
    a1: assert #0 (0) else store();
    #0;
    if (K == 2) disable b;
    if (K == 3) begin
      tick <= 1;
      @(tick);
    end
    if (K == 4) disable a1;
  end
  initial #1 go = 1;
endmodule
module top;
  leaf #(1) u1();
  leaf #(2) u2();
  leaf #(3) u3();
  leaf #(4) u4();
  leaf #(5) u5();
  initial begin
    #2;
    $display("instance 1, no flush: %0d", u1.stored);
    $display("instance 2, disables its outermost block: %0d", u2.stored);
    $display("instance 3, resumes from an event control: %0d", u3.stored);
    $display("instance 4, disables its assertion: %0d", u4.stored);
    $display("instance 5, no flush: %0d", u5.stored);
    $finish;
  end
endmodule
