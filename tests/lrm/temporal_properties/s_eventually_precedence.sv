// Table 16-3: s_eventually binds looser than and, so s_eventually a and b is
// s_eventually (a and b).
module top;
  bit clk, start, a, b;
  int pass, fail;

  property p;
    s_eventually a and b;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("both at the third tick only", 8'b0010_0000, 8'b0010_0000);
    $finish;
  end
endmodule
