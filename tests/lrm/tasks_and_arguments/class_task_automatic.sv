module top;
  class C;
    task hold(input int a);
      #5 $display("a=%0d at %0d", a, $time);
    endtask
  endclass
  C c = new;
  initial c.hold(1);
  initial #1 c.hold(2);
endmodule
