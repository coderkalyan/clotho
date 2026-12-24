// 15.5.1: ->> with a zero delay triggers in the NBA region of the current time
// step, whether the delay is a constant or a variable.
// 9.4.1 (ruling): a delay with any x or z bit is a zero delay.
module t;
   event e, f, g, h;
   int d = 0;
   logic [3:0] u = 4'b1x01;
   int te, tf, tg, th;
   initial @e te = $time;
   initial @f tf = $time;
   initial @g tg = $time;
   initial @h th = $time;
   initial begin
      #1 ->> #0 e;
      ->> #(d) f;
      ->> #(4'b1x01) g;
      ->> #(u) h;
      $display("active: %b %b %b %b", e.triggered, f.triggered, g.triggered, h.triggered);
      #0 $display("inactive: %b %b %b %b", e.triggered, f.triggered, g.triggered, h.triggered);
      #20 $display("constant: %0d", te);
      $display("variable: %0d", tf);
      $display("unknown constant: %0d", tg);
      $display("unknown variable: %0d", th);
   end
endmodule
