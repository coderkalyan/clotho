// The block name may be repeated after end and after each join keyword.
module m;
  int x;
  initial begin
    begin : b
      x = 1;
    end : b
    $display("%0d: x=%0d", $time, x);
    fork : f1
      #1 x = 2;
    join : f1
    $display("%0d: x=%0d", $time, x);
    fork : f2
      #1 x = 3;
    join_any : f2
    $display("%0d: x=%0d", $time, x);
    fork : f3
      #1 x = 4;
    join_none : f3
    #2 $display("%0d: x=%0d", $time, x);
  end
endmodule
