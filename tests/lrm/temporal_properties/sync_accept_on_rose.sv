// 16.12.14: an abort condition may contain a sampled value function with an
// explicit clock, and it is that clock that the function uses.
module top;
  bit clk, start, a, r;
  int pass, fail;

  property p;
    sync_accept_on ($rose(r, @(negedge clk))) ##2 a;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // One bit per tick, leftmost first; the attempt starts at the third tick. r is
  // high at every posedge, and is low at the negedges that dip selects.
  task run(string what, bit [0:7] dip);
    pass = 0;
    fail = 0;
    r = 1;
    for (int i = 0; i < 8; i++) begin
      start = (i == 2);
      #5 clk = 1;
      #5 r = !dip[i];
      #5 clk = 0;
      #5 r = 1;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("r always high", 8'b0000_0000);
    run("r low at a negedge", 8'b0010_0000);
    $finish;
  end
endmodule
