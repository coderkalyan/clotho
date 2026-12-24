// 6.17: an event variable is assigned another event or null, not an integer.
module t;
   event a, b;
   int i, j = 3;
   initial begin
      i = j;
      a = 1;
      $display("%0d %b", i, a == b);
   end
endmodule
