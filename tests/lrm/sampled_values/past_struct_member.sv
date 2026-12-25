// A member of an unpacked structure has past values like a variable. The claim holds at
// the second tick and not at the first.
module top;
  typedef struct {
    int first;
    int second;
  } pair_t;

  bit clk;
  int n = 1;
  pair_t pair;

  cover property (@(posedge clk) $past(pair.second) == 7)
    $display("tick %0d: holds", n);

  initial begin
    pair.first = 5;
    pair.second = 7;
    #5 clk = 1;
    #5 clk = 0;
    n = 2;
    pair.first = 6;
    pair.second = 8;
    #5 clk = 1;
    #5;
  end
endmodule
