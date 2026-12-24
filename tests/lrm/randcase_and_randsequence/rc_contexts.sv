// 18.16: randcase is a statement and may stand in a function, a task and an
// always block. return inside a branch leaves the function.
module top;
  bit tick;
  int first, second, stored;

  function automatic int pick();
    randcase
      0 : return 1;
      3 : return 2;
    endcase
  endfunction

  task automatic store(output int o);
    randcase
      2 : o = 7;
      0 : o = 8;
    endcase
  endtask

  always @(tick)
    randcase
      1 : first++;
      1 : second++;
    endcase

  initial begin
    $display("function: %0d", pick());
    store(stored);
    $display("task: %0d", stored);
    repeat (100)
      #1 tick = !tick;
    #1;
    if (first + second == 100 && first > 20 && first < 80)
      $display("always: both branches taken");
    else
      $display("always: first %0d, second %0d", first, second);
  end
endmodule
