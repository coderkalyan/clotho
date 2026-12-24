// 16.12.3: not returns the opposite of its operand's result, also when the
// operand is a temporal property that is decided at a later tick.
module top;
  bit clk, a, b;
  bit [0:3] start;
  int pass, fail;

  assert property (@(posedge clk) start[0] |-> not always a) else fail++;
  cover property (@(posedge clk) start[0] and (not always a)) pass++;
  assert property (@(posedge clk) start[1] |-> not (a until b)) else fail++;
  cover property (@(posedge clk) start[1] and (not (a until b))) pass++;
  assert property (@(posedge clk) start[2] |-> not s_eventually a) else fail++;
  cover property (@(posedge clk) start[2] and (not s_eventually a)) pass++;
  assert property (@(posedge clk) start[3] |-> not nexttime a) else fail++;
  cover property (@(posedge clk) start[3] and (not nexttime a)) pass++;

  // Leftmost bit first, one bit per tick; "which" is tried from the first.
  task run(string what, int which, bit [0:7] a_trace, bit [0:7] b_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = '0;
      start[which] = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("not always, a ends", 0, 8'b1110_0000, 8'b0000_0000);
    run("not until, a ends without b", 1, 8'b1100_0000, 8'b0000_0000);
    run("not until, a up to b", 1, 8'b1000_0000, 8'b0100_0000);
    run("not s_eventually, a at the third tick", 2, 8'b0010_0000, 8'b0000_0000);
    run("not nexttime, a at the next tick", 3, 8'b0100_0000, 8'b0000_0000);
    $finish;
  end
endmodule
