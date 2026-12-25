package automatic p;
  task hold(input int a);
    #5 $display("a=%0d at %0d", a, $time);
  endtask
endpackage

module top;
  initial p::hold(1);
  initial #1 p::hold(2);
endmodule
