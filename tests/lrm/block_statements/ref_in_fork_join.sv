// A fork-join may use a ref argument in its statements.
module m;
  int x = 5;
  task automatic t(ref int r);
    fork
      #1 r = r + 1;
      #2 $display("%0d: r=%0d", $time, r);
    join
  endtask
  initial begin
    t(x);
    $display("%0d: x=%0d", $time, x);
  end
endmodule
