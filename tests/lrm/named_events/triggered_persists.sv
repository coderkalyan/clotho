// 15.5.3: triggered is true from the trigger until simulation time advances,
// through every region of the time step.
module t;
   event e;
   bit q = 0;
   initial begin
      #1 $display("before: %b", e.triggered);
      -> e;
      $display("active: %b", e.triggered());
      #0 $display("inactive: %b", e.triggered);
      q <= 1;
      @q $display("after nba: %b", e.triggered);
      #1 $display("next time: %b", e.triggered);
   end
endmodule
