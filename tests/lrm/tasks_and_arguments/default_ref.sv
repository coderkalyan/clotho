module top;
  int g = 1;
  task automatic work(ref int r = g);
    r = 5;
    #5;
  endtask
  initial work();
  initial #2 $display("g=%0d", g);
endmodule
