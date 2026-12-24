// 15.5.5.1: after a = c and b = a, a trigger of any of the three affects the
// processes waiting on each of them.
module t;
   event a, b, c;
   bit wa, wb, wc;
   initial begin
      a = c;
      b = a;
      fork
         forever @a wa = 1;
         forever @b wb = 1;
         forever @c wc = 1;
      join_none
      #1 -> a;
      #1 $display("-> a: %b%b%b", wa, wb, wc);
      wa = 0; wb = 0; wc = 0;
      -> b;
      #1 $display("-> b: %b%b%b", wa, wb, wc);
      wa = 0; wb = 0; wc = 0;
      -> c;
      #1 $display("-> c: %b%b%b", wa, wb, wc);
   end
endmodule
