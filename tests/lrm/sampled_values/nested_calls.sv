// 16.9.3, 16.5.1: when the operand is itself a sampled value function call,
// its past value is what that call returned at the prior tick. Tick 1 is not
// printed: the LRM does not define the default sampled value of such a call.
module nested_calls;
  bit clk = 0;
  bit a = 0, b = 0;
  bit [1:0] v = 0;

  bit rose_past, changed_rose, stable_past2;

  cover property (@(posedge clk) $rose($past(a && b)))    rose_past = 1;
  cover property (@(posedge clk) $changed($rose(a && b))) changed_rose = 1;
  cover property (@(posedge clk) $stable($past(v, 2)))    stable_past2 = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 if (n > 1)
      $display("tick %0d: rose(past)=%b changed(rose)=%b stable(past 2)=%b",
               n, rose_past, changed_rose, stable_past2);
    {rose_past, changed_rose, stable_past2} = '0;
    clk = 0;
  endtask

  initial begin
    a = 1; b = 0; v = 1; tick(1);  // a && b is 0
    b = 1;               tick(2);  // 1
    v = 2;               tick(3);  // 1
    a = 0;               tick(4);  // 0
    a = 1;               tick(5);  // 1
    b = 0; v = 3;        tick(6);  // 0
  end
endmodule
