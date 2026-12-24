module top;
  int x;
  int y;
  function automatic void two(int a [2:1]);
    $display("fixed: %0d %0d", a[2], a[1]);
  endfunction
  initial begin
    x = 5;
    y = 6;
    two({x, y});
    $finish;
  end
endmodule
