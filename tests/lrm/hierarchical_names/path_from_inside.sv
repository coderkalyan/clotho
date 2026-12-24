// 23.9, example 2: a path can start with a scope that contains the reference.
module top;
  task t;
    int s;
    begin : b
      int r;
      t.b.r = 1;
      $display("t.b.r %0d", r);
      b.r = 2;
      $display("b.r %0d", r);
      t.s = 3;
      $display("t.s %0d", s);
    end
  endtask

  initial t();
endmodule
