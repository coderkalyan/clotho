// A function may use fork-join_none, with delays inside. It returns at once, and
// neither its return nor that of the task that called it blocks the process or
// ends it, so the child has not started when both have returned.
module m;
  int x, r;
  function automatic int spawn(int d);
    fork
      begin
        x = 1;
        #5 $display("%0d: child", $time);
      end
    join_none
    return d + 1;
  endfunction
  task automatic outer;
    r = spawn(5);
  endtask
  initial begin
    #10;
    outer();
    $display("%0d: r=%0d x=%0d", $time, r, x);
    #1 $display("%0d: x=%0d", $time, x);
  end
endmodule
