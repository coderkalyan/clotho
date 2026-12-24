// 24.7, 9.3.2: $exit terminates the thread that calls it, and a thread it forked
// that has not started yet.
module top;
endmodule

program p1;
  initial begin
    fork
      $display("child started");
    join_none
    $exit();
    $display("caller continued");
  end
endprogram

program p2;
  initial #20 $display("p2 done");
endprogram
