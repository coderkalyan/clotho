module top;
  int g = 1;
  task show_later(input int a);
    #5 $display("a=%0d", a);
  endtask
  initial show_later(g);
  initial #2 g = 2;
endmodule
