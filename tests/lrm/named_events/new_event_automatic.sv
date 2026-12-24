// 6.17, 6.21: an automatic event variable is a new event in each activation,
// with its own waiters and its own triggered state.
module t;
   task automatic run(int id, int d);
      event e;
      fork
         @e $display("run %0d at %0d", id, $time);
         wait (e.triggered) #1 $display("run %0d state at %0d", id, $time);
         #d -> e;
      join
   endtask
   initial fork
      run(1, 5);
      run(2, 3);
   join
endmodule
