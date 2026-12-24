// 12.7.1, 6.21: a declared loop variable is automatic even in a static task,
// so two processes in the same loop do not disturb each other.
module t;
  task run();
    for (int i = 0; i < 3; i++) begin
      #2;
      $display("%0d %0d", $time, i);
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
