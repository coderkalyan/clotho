module top;
  int y = 0;
  task produce(output int r);
    #5 r = 3;
    #5;
  endtask
  initial @(y) $display("changed at %0d", $time);
  initial produce(y);
endmodule
