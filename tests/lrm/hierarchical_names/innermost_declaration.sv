// 23.9: a simple name is the innermost declaration, or else one of an enclosing scope.
module top;
  int v = 1;
  int w = 4;

  task t;
    int v;
    v = 2;
    begin : b
      int v;
      v = 3;
      w = w + v;
      $display("block %0d", v);
    end
    $display("task %0d", v);
  endtask

  initial begin
    t();
    $display("module %0d", v);
    $display("written from the block %0d", w);
  end
endmodule
