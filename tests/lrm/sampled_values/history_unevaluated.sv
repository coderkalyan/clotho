// 16.9.3: the past value comes from the prior time step in which the clocking
// event occurred, whether or not the function was evaluated in that step. Here
// the prior ticks are skipped by a false left operand of &&, or come before
// the expect statement starts.
module history_unevaluated;
  bit clk = 0;
  bit en = 0;
  logic [3:0] a = 4'd1, b = 4'd2;
  bit guarded;

  cover property (@(posedge clk) en && ($past(a + b) == 4'd9)) guarded = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: guarded=%b", n, guarded);
    guarded = 0;
    clk = 0;
  endtask

  initial begin
    tick(1);                          // a + b is 3
    a = 4'd3;            tick(2);     // 5
    b = 4'd6;            tick(3);     // 9
    a = 4'd7; en = 1;    tick(4);     // 13
    a = 4'd6; b = 4'd7; en = 0;
    tick(5);                          // 13
  end

  initial begin
    #32;  // between ticks 3 and 4
    expect (@(posedge clk) $past(a + b) == 4'd9)
      $display("expect past: match");
    else
      $display("expect past: no match");
    #7;   // between ticks 4 and 5
    expect (@(posedge clk) $stable(a + b))
      $display("expect stable: match");
    else
      $display("expect stable: no match");
  end
endmodule
