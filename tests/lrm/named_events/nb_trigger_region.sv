// 15.5.1: ->> triggers the event in the NBA region, after the Active and
// Inactive regions.
module t;
   event e;
   bit q = 0;
   initial begin
      #1 ->> e;
      $display("active: %b", e.triggered);
      #0 $display("inactive: %b", e.triggered);
      q <= 1;
      @q $display("after nba: %b", e.triggered);
   end
endmodule
