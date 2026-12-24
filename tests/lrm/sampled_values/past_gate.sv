// expression2 gates the clock: only ticks at which it was true are counted. A call
// without it for the same variable counts every tick. v is n at tick n.
module top;
  bit clk, en;
  int v;
  int one, two;
  int n = 1;
  bit en_table[1:6] = '{1, 0, 1, 0, 0, 1};
  int one_table[1:6] = '{0, 1, 1, 3, 3, 3};
  int two_table[1:6] = '{0, 0, 0, 1, 1, 1};
  bit [1:6] one_ok, two_ok, ungated_ok;

  cover property (@(posedge clk) $past(v, , en) == one) one_ok[n] = 1;
  cover property (@(posedge clk) $past(v, 2, en) == two) two_ok[n] = 1;
  cover property (@(posedge clk) $past(v) == n - 1) ungated_ok[n] = 1;

  initial begin
    repeat (6) begin
      v = n;
      en = en_table[n];
      one = one_table[n];
      two = two_table[n];
      #5 clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
    $display("one gated tick back: holds at ticks %b", one_ok);
    $display("two gated ticks back: holds at ticks %b", two_ok);
    $display("ungated: holds at ticks %b", ungated_ok);
  end
endmodule
