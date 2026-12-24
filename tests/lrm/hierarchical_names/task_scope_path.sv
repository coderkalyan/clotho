// 23.6: a static task is a level of the path, and so is a named block in it.
module top;
  task t;
    int x;
    begin : b
      int r;
      r = 12;
    end
    x = 11;
  endtask

  initial begin
    t();
    $display("variable %0d", top.t.x);
    $display("block %0d", top.t.b.r);
  end
endmodule
