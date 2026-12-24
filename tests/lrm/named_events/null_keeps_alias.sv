// 15.5.5.2: assigning null to one variable leaves another variable associated
// with the synchronization queue. The null variable can be merged again.
module t;
   event a, b;
   initial begin
      b = a;
      a = null;
      $display("null: a %b, b %b", a == null, b == null);
      fork
         @b $display("b at %0d", $time);
      join_none
      #1 -> b;
      a = b;
      fork
         @a $display("a at %0d", $time);
      join_none
      #1 -> b;
   end
endmodule
