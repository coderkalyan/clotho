// 15.5.1, 9.4.5: ->> with a repeat event control triggers once, at the given
// occurrence of the event.
module t;
   event go, e;
   always @e $display("count: %0d", $time);
   initial begin
      ->> repeat (3) @(go) e;
      repeat (4) #1 -> go;
   end
endmodule
