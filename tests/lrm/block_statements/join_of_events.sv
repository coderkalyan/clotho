// A fork waits for two events in either order, or at the same time.
module m;
  event a, b;
  initial begin
    fork
      @a;
      @b;
    join
    $display("%0d: joined", $time);
    fork
      @a;
      @b;
    join
    $display("%0d: joined", $time);
  end
  initial begin
    #1 ->b;
    #2 ->a;
    #4 ->a;
    ->b;
  end
endmodule
