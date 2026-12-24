// The past value of a queue element is the value it had, not what the queue holds now.
// The claim holds at the second tick and not at the first.
module top;
  bit clk;
  int n = 1;
  int q[$] = '{6};

  cover property (@(posedge clk) $past(q[0]) == 7)
    $display("tick %0d: holds", n);

  initial begin
    q = '{7};
    #5 clk = 1;
    #5 clk = 0;
    n = 2;
    q = '{8};
    #5 clk = 1;
    #5;
  end
endmodule
