// 15.5.1: ->> with an event control triggers in the NBA region of the time step
// in which the control occurs, for an edge and for a named event.
module t;
   event e, f, go;
   bit clk = 1;
   int te, tf;
   initial @e te = $time;
   initial @f tf = $time;
   initial begin
      ->> @(posedge clk) e;
      ->> @(go) f;
      #2 clk = 0;
      #3 clk = 1;
      -> go;
      #0 $display("inactive: %b %b", e.triggered, f.triggered);
      #1 $display("edge: %0d", te);
      $display("event: %0d", tf);
   end
endmodule
