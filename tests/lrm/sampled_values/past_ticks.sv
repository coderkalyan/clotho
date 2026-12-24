// $past gives the value sampled k ticks before, or the default sampled value when there
// have not been k ticks. v is 20, 21, 22, 23, 24 at the five ticks.
module top;
  bit clk;
  int v = 5;
  int one, three;
  int n = 1;
  parameter N = 3;
  int one_table[1:5] = '{5, 20, 21, 22, 23};
  int three_table[1:5] = '{5, 5, 5, 20, 21};
  bit [1:5] one_ok, three_ok;

  cover property (@(posedge clk) $past(v) == one) one_ok[n] = 1;
  cover property (@(posedge clk) $past(v, N) == three) three_ok[n] = 1;

  initial begin
    v = 20;
    repeat (5) begin
      one = one_table[n];
      three = three_table[n];
      #5 clk = 1;
      #5 clk = 0;
      v = v + 1;
      n = n + 1;
    end
    $display("one tick back: holds at ticks %b", one_ok);
    $display("three ticks back: holds at ticks %b", three_ok);
  end
endmodule
