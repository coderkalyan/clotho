// 24.7: $exit terminates the program's other initial procedures and the threads
// forked by one that has already ended, and leaves other programs running.
module top;
endmodule

program p1;
  initial
    fork
      #10 $display("child ran");
    join_none
  initial #5 $exit();
  initial #15 $display("other initial ran");
endprogram

program p2;
  initial #20 $display("p2 done");
endprogram
