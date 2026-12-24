// 24.7: $exit called from a forked thread terminates that thread and the initial
// procedure it descends from, whether that waits on a delay or on the join.
module top;
endmodule

program p1;
  initial begin
    fork
      begin
        #5 $exit();
        $display("child continued");
      end
    join_none
    #10 $display("parent ran after its delay");
  end
endprogram

program p2;
  initial begin
    fork
      $exit();
    join
    $display("parent ran after the join");
  end
endprogram

program p3;
  initial #20 $display("p3 done");
endprogram
