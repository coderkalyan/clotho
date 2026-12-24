// 15.5.5, 6.17: an assignment changes only the variable assigned. After a = b
// and a = c, a and c are merged and b is separate from both.
module t;
   event a, b, c;
   bit wb, wc;
   initial begin
      a = b;
      a = c;
      fork
         forever @b wb = 1;
         forever @c wc = 1;
      join_none
      #1 -> a;
      #1 $display("-> a: b %b, c %b", wb, wc);
      wb = 0; wc = 0;
      -> b;
      #1 $display("-> b: b %b, c %b", wb, wc);
   end
endmodule
