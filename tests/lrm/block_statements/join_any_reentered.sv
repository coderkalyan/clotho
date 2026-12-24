// Processes left over from an earlier fork end while the parent waits in a later
// one: at 2 and 3 during round 2, at 4 and 5 during the last join. None of them
// is a process that the later fork waits for.
module m;
  initial begin
    for (int i = 1; i <= 2; i++) begin
      fork
        #2;
        #2;
        #3;
      join_any
      $display("%0d: round %0d", $time, i);
    end
    fork
      #3;
      #4;
    join
    $display("%0d: joined", $time);
  end
endmodule
