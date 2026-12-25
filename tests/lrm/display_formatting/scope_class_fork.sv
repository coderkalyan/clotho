// %m in a named fork of a class method includes the class, the method and the
// fork.
module top;
  class Worker;
    task run();
      fork : CF
        $display("%m");
      join
    endtask
  endclass
  initial begin
    Worker w;
    w = new;
    w.run();
  end
endmodule
