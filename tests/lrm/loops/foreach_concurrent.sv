// 12.7.3: the loop variables are automatic even in a static task, so two
// processes in the same loop do not disturb each other.
module t;
  int a [3];

  task run();
    foreach (a[i]) begin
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
