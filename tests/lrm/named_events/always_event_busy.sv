// 15.5.2: an always procedure blocked further on in its body is not waiting on
// the event at its start, so a trigger of that event then has no effect on it.
module t;
   event e, go, ev;
   bit clk = 0;
   always @e begin
      $display("start at %0d", $time);
      @go $display("go at %0d", $time);
   end
   always @(posedge clk) begin
      @ev $display("clocked at %0d", $time);
   end
   initial begin
      #1 -> e;
      #1 -> e;
      #1 -> go;
      #1 -> e;
      #1 -> go;
      #6 clk = 1;
      #1 clk = 0;
      #1 clk = 1;
      #1 -> ev;
   end
endmodule
