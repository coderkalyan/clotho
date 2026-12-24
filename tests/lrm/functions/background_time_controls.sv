// 13.4.4: the fork-join_none of a function may contain any statement that is legal
// in a task: time controls, blocking forks and task calls.
module top;
  event ev, a, b;
  int v;
  bit ok = 1;
  bit clk;

  default clocking cb @(posedge clk);
  endclocking

  task t();
    #1;
  endtask

  function void f();
    fork
      begin
        #1 $display("%0d delay", $time);
        @ev $display("%0d event", $time);
        wait (v == 3) $display("%0d wait", $time);
        v = #1 4;
        $display("%0d assignment delay", $time);
        fork
          #1;
          #2;
        join
        $display("%0d join", $time);
        fork
          #1;
          #3;
        join_any
        $display("%0d join_any", $time);
        wait fork;
        $display("%0d wait fork", $time);
        t();
        $display("%0d task", $time);
        wait_order (a, b) $display("%0d wait_order", $time);
        else $display("%0d wait_order failed", $time);
        ##1 $display("%0d cycle delay", $time);
        #1;
        expect (@(posedge clk) ok) $display("%0d expect", $time);
        else $display("%0d expect failed", $time);
      end
    join_none
  endfunction

  initial begin
    f();
    #3 -> ev;
    #2 v = 3;
    #8 -> a;
    #1 -> b;
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
  end
endmodule
