// 16.12.14, 16.12.7: the evaluation of an implication includes that of its
// antecedent, so an abort acts on it from the first tick to the last.
module top;
  bit clk, a, b, c, r;
  int f_accept, f_sync_accept, f_reject, f_sync_reject;

  property p;
    (a ##[1:2] b) |=> c;
  endproperty

  assert property (@(posedge clk) accept_on (r) p) else f_accept++;
  assert property (@(posedge clk) sync_accept_on (r) p) else f_sync_accept++;
  assert property (@(posedge clk) reject_on (r) p) else f_reject++;
  assert property (@(posedge clk) sync_reject_on (r) p) else f_sync_reject++;

  // Leftmost bit first, one bit per tick. Every tick starts an attempt.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace, bit [0:7] c_trace,
           bit [0:7] r_trace);
    f_accept = 0;
    f_sync_accept = 0;
    f_reject = 0;
    f_sync_reject = 0;
    for (int i = 0; i < 8; i++) begin
      a = a_trace[i];
      b = b_trace[i];
      c = c_trace[i];
      r = r_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s, failures: accept_on=%0d sync_accept_on=%0d reject_on=%0d sync_reject_on=%0d",
             what, f_accept, f_sync_accept, f_reject, f_sync_reject);
  endtask

  initial begin
    // The attempt that starts at the tick of r is rejected in every run.
    run("antecedent pending, no match later",
        8'b1100_0000, 8'b0000_0000, 8'b0000_0000, 8'b0100_0000);
    run("antecedent fails at the tick of r",
        8'b0000_0000, 8'b0000_0000, 8'b0000_0000, 8'b0100_0000);
    run("antecedent pending, match later",
        8'b1000_0000, 8'b0010_0000, 8'b0000_0000, 8'b0100_0000);
    run("consequent at the tick of r",
        8'b1000_0000, 8'b0100_0000, 8'b1111_0000, 8'b0010_0000);
    $finish;
  end
endmodule
