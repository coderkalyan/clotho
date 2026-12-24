// join waits for the processes spawned by this fork, not for their descendants.
module m;
  initial begin
    fork
      begin
        fork
          #5 $display("%0d: grandchild", $time);
        join_none
      end
      #2;
    join
    $display("%0d: after", $time);
  end
endmodule
