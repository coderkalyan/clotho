// 15.5.5.2, 6.17: a synchronization object lasts while a variable refers to it,
// here longer than the automatic variable it was created for.
module t;
   event a, b;
   function automatic event make();
      event e;
      return e;
   endfunction
   initial begin
      a = make();
      b = make();
      $display("distinct: %b", a != b);
      fork
         @a $display("a at %0d", $time);
         @b $display("b at %0d", $time);
      join_none
      #1 -> b;
      #1 -> a;
   end
endmodule
