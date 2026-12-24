module top;
  int y = 1;
  int copy;
  always_comb copy = y;
  task automatic inner(ref int r);
    #5 r = 4;
    #5;
  endtask
  task automatic outer(ref int r);
    inner(r);
  endtask
  initial outer(y);
  initial @(y) $display("y=%0d at %0d", y, $time);
  initial #7 $display("copy=%0d", copy);
endmodule
