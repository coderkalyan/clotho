module automatic top;
  task static hold(input int a);
    #5 $display("a=%0d at %0d", a, $time);
  endtask
  initial hold(1);
  initial #1 hold(2);
endmodule
