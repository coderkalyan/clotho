// 12.7.2: each execution of a repeat runs its own fixed number of times, even
// when two processes are in the same statement of a static task.
module t;
  task run();
    repeat (3) begin
      #2;
      $display("%0d", $time);
    end
  endtask

  initial
    fork
      run();
      begin
        #1;
        run();
      end
    join
endmodule
