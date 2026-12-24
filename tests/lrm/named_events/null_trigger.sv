// 15.5.5.2, 15.5.3: triggering a null event has no effect, and its triggered
// method returns false.
module t;
   event n = null;
   initial begin
      #1 -> n;
      ->> n;
      $display("triggered: %b", n.triggered);
      #1 $display("null: %b", n == null);
   end
endmodule
