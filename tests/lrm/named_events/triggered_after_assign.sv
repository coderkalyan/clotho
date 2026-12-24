// 6.17, 15.5.3: the triggered state belongs to the synchronization object, so
// it is the state of the object a variable refers to now.
module t;
   event a, b, c;
   initial begin
      #1 -> a;
      b = a;
      $display("b: %b", b.triggered);
      a = c;
      $display("a: %b", a.triggered);
      $display("b: %b", b.triggered);
   end
endmodule
