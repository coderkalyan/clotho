// A variable declared in a fork-join_none may be initialized from a ref argument.
// It takes the value on entry to the fork. An output argument is not passed by
// reference, so it may be used in the initializer and in the statements.
module m;
  int x = 5;
  int y;
  task automatic t(ref int r, output int o);
    o = 7;
    fork
      int k = r;
      int n = o;
      begin
        #1;
        $display("%0d initialized from ref: %0d", $time, k);
        $display("%0d initialized from output: %0d", $time, n);
        $display("%0d output in a statement: %0d", $time, o);
      end
    join_none
  endtask
  initial begin
    t(x, y);
    x = 9;
  end
endmodule
