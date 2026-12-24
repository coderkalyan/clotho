// 23.3.2, 13.3.2, 9.4.1: a delay in a static task reads the input port of the instance that
// holds the task. The calls overlap, and each instance keeps its own argument.
module waiter(input logic [7:0] d);
  task pause(input integer call);
    #(d) $display("d=%0d, call %0d: time %0d", d, call, $time);
  endtask
  initial begin
    #1;
    pause(1);
    pause(2);
  end
endmodule

module top;
  waiter a(8'd3);
  waiter b(8'd5);
endmodule
