// 6.22.5: no casting rule converts an event to an integer.
module t;
   event a, b;
   int i, j = 3;
   initial begin
      i = a;
      a = b;
      $display("%0d %b", i, a == b);
   end
endmodule
