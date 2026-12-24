// 20.11, 16.14.3: cover sequence is a concurrent cover directive; Off and PassOff both apply to it.
module top;
  bit clk;
  bit v = 1;
  int n;

  c1: cover sequence (@(posedge clk) v) $display("tick %0d: match", n);

  task tick;
    n++;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    tick;
    $assertcontrol(7, 1, 2);
    tick;
    $assertcontrol(6, 1, 2);
    tick;
    $assertcontrol(4, 1, 2);
    tick;
    $assertcontrol(3, 1, 2);
    tick;
  end
endmodule
