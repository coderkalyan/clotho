module top;
  task automatic hold(input int a);
    int n;
    n = 10 * a;
    #5 $display("a=%0d n=%0d at %0d", a, n, $time);
  endtask
  initial hold(1);
  initial #1 hold(2);
endmodule
