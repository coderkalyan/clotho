// 24.3: a thread forked in a module function called from a program's initial
// procedure is a descendant of that procedure and ends with the program.
module top;
  p1 u1();
  p2 u2();
  function void spawn();
    fork
      #10 $display("child ran");
    join_none
  endfunction
endmodule

program p1;
  initial begin
    top.spawn();
    #1;
  end
endprogram

program p2;
  initial #20 $display("p2 done");
endprogram
