// A pending update is released by a trigger made through an event argument of a task.
module t;
  event e;
  int x = 0;
  task trig(event ev);
    -> ev;
  endtask
  initial begin
    x <= @e 7;
    #1 $display("before x=%0d", x);
    trig(e);
    #1 $display("after x=%0d", x);
  end
endmodule
