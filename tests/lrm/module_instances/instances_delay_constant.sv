// 23.3.2, 9.4.1: the delay in an automatic task reads the input port of its own instance,
// where the port is connected to a constant. The constant reaches the port during time 0
// (4.9.1), so the task is called at time 1.
module waiter(input integer d);
  task automatic pause;
    #(d) $display("d=%0d: time %0d", d, $time);
  endtask
  initial begin
    #1;
    pause();
  end
endmodule

module top;
  waiter u0(1);
  waiter u1(2);
endmodule
