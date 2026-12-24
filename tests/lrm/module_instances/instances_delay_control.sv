// 23.3.2, 9.4.1: a delay control that reads an input port waits for the value of its own
// instance, each time it is reached. Both instances are waiting at once.
module waiter(input logic [7:0] d);
  initial begin
    #1;
    repeat (2) #(d) $display("d=%0d: time %0d", d, $time);
  end
endmodule

module top;
  waiter a(8'd3);
  waiter b(8'd5);
endmodule
