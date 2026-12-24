// Processes that end without blocking still release the parent.
module m;
  int x, y;
  initial begin
    fork
      x = 1;
      y = 2;
    join
    $display("%0d: join x=%0d y=%0d", $time, x, y);
    fork
      x = 3;
      y = 4;
    join_any
    $display("%0d: join_any", $time);
    #1 $display("%0d: x=%0d y=%0d", $time, x, y);
  end
endmodule
