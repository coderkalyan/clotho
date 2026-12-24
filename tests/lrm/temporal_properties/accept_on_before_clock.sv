// F.3.4.3.3, F.5.1.2, 16.12.14: accept_on in the consequent of a multiclocked
// implication acts before the first tick of the consequent's clock: after |=>
// from the time step that follows the match, after |-> from that of the match.
module top;
  bit c1, c2, s, r, a;
  int f_nonoverlapped, f_overlapped;

  assert property (@(posedge c1) s |=> accept_on (r) @(posedge c2) a)
    else f_nonoverlapped++;
  assert property (@(posedge c1) s |-> accept_on (r) @(posedge c2) a)
    else f_overlapped++;

  // A tick of c1, where s holds, and later one of c2, where a does not. r may be
  // high up to the time step of c1, so that it is sampled high in that step and
  // in no later one, or for a while between the two ticks.
  task run(string what, bit up_to_c1, bit between);
    f_nonoverlapped = 0;
    f_overlapped = 0;
    s = 1;
    r = up_to_c1;
    #5 c1 = 1;
    r = 0;
    #5 c1 = 0;
    #5 r = between;
    #5 r = 0;
    #5 c2 = 1;
    #5 c2 = 0;
    $display("%s, |=>: fail=%0d", what, f_nonoverlapped);
    $display("%s, |->: fail=%0d", what, f_overlapped);
  endtask

  initial begin
    run("no abort", 1'b0, 1'b0);
    run("between the ticks", 1'b0, 1'b1);
    run("at the tick of c1 only", 1'b1, 1'b0);
    $finish;
  end
endmodule
