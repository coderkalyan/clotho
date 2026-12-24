// 24.3.1: a thread forked by a module function inherits the scheduling region of
// the program thread that called the function.
module top;
  int q = 0;
  p u();
  initial #5 q <= 7;
  function void spawn();
    fork
      #5 $display("q=%0d", q);
    join_none
  endfunction
endmodule

program p;
  initial begin
    top.spawn();
    #10;
  end
endprogram
