// 15.5.1, 9.4.5 (ruling): ->> with a repeat count that is zero, negative or
// unknown waits for no event, as if there were no repeat event control. It
// triggers in the NBA region of the current time step.
module t;
   event e, f, g, go;
   int n = -1;
   integer u = 'x;
   int te, tf, tg;
   initial @e te = $time;
   initial @f tf = $time;
   initial @g tg = $time;
   initial begin
      #1 ->> repeat (0) @(go) e;
      ->> repeat (n) @(go) f;
      ->> repeat (u) @(go) g;
      $display("active: %b %b %b", e.triggered, f.triggered, g.triggered);
      #1 -> go;
      #1 $display("zero: %0d", te);
      $display("negative: %0d", tf);
      $display("unknown: %0d", tg);
   end
endmodule
