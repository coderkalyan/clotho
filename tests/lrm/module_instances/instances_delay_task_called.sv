// 23.3.2, 23.6, 9.4.1: a task called by a hierarchical name from another module delays by
// the input port of the instance named in the call.
module waiter(input logic [7:0] d);
  task pause;
    #(d) $display("d=%0d: time %0d", d, $time);
  endtask
endmodule

module top;
  waiter a(8'd3);
  waiter b(8'd5);
  initial begin
    #1;
    fork
      a.pause();
      b.pause();
    join
    $display("both done: time %0d", $time);
  end
endmodule
