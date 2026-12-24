// 16.12.14, 16.12.5: an abort operator may be an operand of and. An abort decides
// that operand only, so an attempt whose other operand is false is not covered.
module top;
  bit clk, start, a, r;
  int n_accept, n_sync_accept, n_reject, n_sync_reject;

  cover property (@(posedge clk) start and (accept_on (r) ##2 a)) n_accept++;
  cover property (@(posedge clk) start and (sync_accept_on (r) ##2 a)) n_sync_accept++;
  cover property (@(posedge clk) start and (reject_on (r) ##2 a)) n_reject++;
  cover property (@(posedge clk) start and (sync_reject_on (r) ##2 a)) n_sync_reject++;

  // Leftmost bit first, one bit per tick; start is high at the first only. r_at
  // drives r at the tick, r_after between it and the next one.
  task run(string what, bit [0:7] a_trace, bit [0:7] r_at, bit [0:7] r_after);
    n_accept = 0;
    n_sync_accept = 0;
    n_reject = 0;
    n_sync_reject = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      r = r_at[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5 r = r_after[i];
      #5 r = 0;
      #5;
    end
    $display("%s, passes: accept_on=%0d sync_accept_on=%0d reject_on=%0d sync_reject_on=%0d",
             what, n_accept, n_sync_accept, n_reject, n_sync_reject);
  endtask

  initial begin
    run("no abort, a holds", 8'b0010_0000, 8'b0000_0000, 8'b0000_0000);
    run("at the second tick, a fails", 8'b0000_0000, 8'b0100_0000, 8'b0000_0000);
    run("between ticks, a holds", 8'b0010_0000, 8'b0000_0000, 8'b1000_0000);
    run("between ticks, a fails", 8'b0000_0000, 8'b0000_0000, 8'b1000_0000);
    $finish;
  end
endmodule
