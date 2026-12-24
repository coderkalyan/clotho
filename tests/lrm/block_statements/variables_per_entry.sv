// Seen from a process two forks down: the loop has one j, which ends at 4; each
// iteration has its own b; each fork its own k, set on entry; each process its
// own n, set only when that process starts, after the loop. "nested": a block
// entered twice inside one forked process has its own v for each entry.
module m;
  task automatic by_task;
    for (int j = 1; j <= 3; j++) begin
      automatic int b = 10 * j;
      fork
        automatic int k = j;
        begin
          automatic int n = j;
          fork
            #k $display("%0d task: k=%0d b=%0d n=%0d j=%0d", $time, k, b, n, j);
          join_none
          n = n + k;
        end
      join_none
    end
  endtask
  function automatic void by_function();
    for (int j = 1; j <= 3; j++) begin
      automatic int b = 10 * j;
      fork
        automatic int k = j;
        begin
          automatic int n = j;
          fork
            #k $display("%0d function: k=%0d b=%0d n=%0d j=%0d", $time, k, b, n, j);
          join_none
          n = n + k;
        end
      join_none
    end
  endfunction
  initial begin
    by_task();
    #10 by_function();
    #10;
    for (int j = 1; j <= 3; j++) begin
      automatic int b = 10 * j;
      fork
        automatic int k = j;
        begin
          automatic int n = j;
          fork
            #k $display("%0d initial: k=%0d b=%0d n=%0d j=%0d", $time, k, b, n, j);
          join_none
          n = n + k;
        end
      join_none
    end
    #10;
    fork
      begin
        for (int i = 1; i <= 2; i++) begin
          automatic int v = 10 * i;
          fork
            #(v / 10) $display("%0d nested: v=%0d", $time, v);
          join_none
        end
      end
    join
  end
endmodule
