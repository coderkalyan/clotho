// 15.5, 9.4.2.1: a named event can be one of several events in an event
// expression, next to other named events and edges.
module t;
   event a, b;
   bit clk = 0;
   initial repeat (3) begin
      @(a or posedge clk, b);
      $display("woke at %0d", $time);
   end
   initial begin
      #1 -> a;
      #1 clk = 1;
      #1 clk = 0;
      #1 -> b;
   end
endmodule
