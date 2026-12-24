// 24.3: forked threads are terminated only when all initial procedures of the
// program have ended, not when the one that forked them has.
module top;
endmodule

program p;
  initial
    fork
      #5 $display("child ran");
    join_none
  initial #10 $display("second initial done");
endprogram
