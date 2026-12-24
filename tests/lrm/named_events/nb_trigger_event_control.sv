// 15.5.1: ->> with an event control does not block, and triggers once, when
// the event control occurs.
module t;
   event e, go;
   always @e $display("e at %0d", $time);
   initial begin
      #1 ->> @(go) e;
      $display("statement done at %0d", $time);
   end
   initial begin
      #4 -> go;
      #2 -> go;
   end
endmodule
