// A ref static argument may be used in the statements of a fork-join_none.
module m;
  int x = 5;
  task automatic t(ref static int r);
    fork
      #1 r = r + 1;
    join_none
  endtask
  initial begin
    t(x);
    #2 $display("%0d: x=%0d", $time, x);
  end
endmodule
