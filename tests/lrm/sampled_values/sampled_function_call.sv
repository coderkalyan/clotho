// A function in a sampled expression is applied to the sampled values of its
// arguments: the Preponed value of a variable, the current value of triggered.
module top;
  bit clk;
  event e;
  int a = 1;
  int n = 1;
  int value;

  function automatic int combine(input int number, input bit triggered);
    return 10 * number + triggered;
  endfunction

  cover property (@(posedge clk) $sampled(combine(a, e.triggered)) == value)
    $display("tick %0d: holds", n);

  initial begin
    value = 11;
    #10 a = 2;
    -> e;
    clk = 1;                  // tick 1: a sampled as 1, e triggered
    #5 clk = 0;
    n = 2;
    value = 20;
    #5 clk = 1;               // tick 2: a sampled as 2, e not triggered
    #5;
  end
endmodule
