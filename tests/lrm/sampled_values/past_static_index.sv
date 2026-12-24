// The past value of mem[i] uses the past value of a static i.
module top;
  bit clk;
  bit i;
  int value;
  int n = 1;
  int mem[2] = '{10, 20};

  cover property (@(posedge clk) $past(mem[i]) == value)
    $display("tick %0d: holds", n);

  initial begin
    value = 10;
    #5 clk = 1;               // tick 1: mem[0] = 10
    #5 clk = 0; n = 2;
    i = 1;
    value = 10;
    #5 clk = 1;               // tick 2: mem[1] = 20
    #5 clk = 0; n = 3;
    i = 0;
    mem[1] = 21;
    value = 20;
    #5 clk = 1;               // tick 3
    #5;
  end
endmodule
