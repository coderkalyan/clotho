// 15.5.1: a delayed ->> also triggers in the NBA region of the time step in
// which the delay expires.
module t;
   event e;
   initial ->> #5 e;
   initial begin
      #5 $display("active: %b", e.triggered);
      #0 $display("inactive: %b", e.triggered);
      @e $display("e at %0d", $time);
   end
endmodule
