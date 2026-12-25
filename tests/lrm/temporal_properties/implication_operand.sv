// Table 16-3: always binds looser than |->, so always a |-> b needs no
// parentheses. nexttime and until bind tighter, and take an implication as their
// operand only in parentheses.
module top;
  bit clk, start, a, b, c;
  int f_always, f_nexttime, f_until;

  assert property (@(posedge clk) start |-> always a |-> b) else f_always++;
  assert property (@(posedge clk) start |-> nexttime (a |-> b)) else f_nexttime++;
  assert property (@(posedge clk) start |-> a until (b |-> c)) else f_until++;

  // Leftmost bit first, one bit per tick; the attempts start at the first. a is
  // high without b at some tick of each run, which ends the attempt of always.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace);
    f_always = 0;
    f_nexttime = 0;
    f_until = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, failures: always=%0d nexttime=%0d until=%0d",
             what, f_always, f_nexttime, f_until);
  endtask

  initial begin
    run("a without b at the third tick", 8'b0110_0000, 8'b0100_0000);
    run("a without b at the second tick", 8'b0100_0000, 8'b0000_0000);
    run("b without c while a ends", 8'b1001_0000, 8'b1100_0000);
    $finish;
  end
endmodule
