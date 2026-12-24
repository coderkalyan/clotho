// 6.17: legal assignments, for comparison with the illegal_assign designs.
module t;
   event a, b;
   int i, j = 3;
   initial begin
      i = j;
      a = b;
      $display("%0d %b", i, a == b);
   end
endmodule
