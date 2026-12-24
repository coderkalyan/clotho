// 24.3, 9.6.1: when all initial procedures of a program have ended, all their
// descendants are terminated, including one whose own parent has ended. Another
// program's threads go on, and wait fork holds that program.
module top;
endmodule

program p1;
  initial begin
    fork
      fork
        #10 $display("p1 grandchild ran");
      join_none
      #10 $display("p1 child ran");
    join_none
    #1;
  end
endprogram

program p2;
  initial begin
    fork
      #20 $display("p2 child ran");
    join_none
    wait fork;
    $display("p2 done");
  end
endprogram
