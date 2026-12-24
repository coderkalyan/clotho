// 23.3.2.1, 9.4.1: the delay in an automatic task reads the input port of its own instance,
// where the port has its default value in u0, which leaves it out, and a constant in u1.
module waiter(input integer d = 3);
  task automatic pause;
    #(d) $display("d=%0d: time %0d", d, $time);
  endtask
  initial begin
    #1;
    pause();
  end
endmodule

module top;
  waiter u0();
  waiter u1(1);
endmodule
