// @* covers the right-hand side but not a variable used only in the delay.
module t;
  int b = 1, dly = 2, y = 0;
  function int f(int v);
    $display("eval t=%0d", $time);
    return v;
  endfunction
  always @* y = #dly f(b);
  initial begin
    #1 dly = 3;
    #4 b = 5;
    #10 $display("y=%0d", y);
  end
endmodule
