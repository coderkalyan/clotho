// 6.17, 6.21, 13.3.2: an automatic event of a block is a new event on each
// entry, and a static one of a block or a task the same event throughout. All
// passes and calls are in one time step, so the triggered state of the first
// still holds in the second.
module t;
   task visit(int i);
      event ts;
      $display("call %0d before: %b", i, ts.triggered);
      -> ts;
      $display("call %0d after: %b", i, ts.triggered);
   endtask
   initial begin
      for (int i = 0; i < 2; i++) begin
         static event s;
         automatic event a;
         $display("%0d before: static %b, automatic %b", i, s.triggered, a.triggered);
         -> s;
         -> a;
         $display("%0d after: static %b, automatic %b", i, s.triggered, a.triggered);
      end
      visit(0);
      visit(1);
   end
   initial begin
      static event w;
      fork
         @w $display("waiter at %0d", $time);
      join_none
      #5 -> w;
   end
endmodule
