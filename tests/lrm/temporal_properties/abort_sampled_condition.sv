// 16.12.14, 16.5.1: the condition of each abort operator is sampled, unlike that
// of disable iff: a change in the time step of the tick is not seen at it.
module top;
  bit clk, start, r;
  bit low = 0, high = 1;
  int f_accept, f_sync_accept, f_reject, f_sync_reject;

  assert property (@(posedge clk) start |-> accept_on (r) low) else f_accept++;
  assert property (@(posedge clk) start |-> sync_accept_on (r) low) else f_sync_accept++;
  assert property (@(posedge clk) start |-> reject_on (r) high) else f_reject++;
  assert property (@(posedge clk) start |-> sync_reject_on (r) high) else f_sync_reject++;

  // Attempts of one tick, with r changing at that tick.
  task run(string what, bit r_before, bit r_from_tick);
    f_accept = 0;
    f_sync_accept = 0;
    f_reject = 0;
    f_sync_reject = 0;
    start = 1;
    r = r_before;
    #5 clk = 1;
    r = r_from_tick;
    #5 clk = 0;
    start = 0;
    r = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s, failures: accept_on=%0d sync_accept_on=%0d reject_on=%0d sync_reject_on=%0d",
             what, f_accept, f_sync_accept, f_reject, f_sync_reject);
  endtask

  initial begin
    run("rises at the tick", 1'b0, 1'b1);
    run("falls at the tick", 1'b1, 1'b0);
    $finish;
  end
endmodule
