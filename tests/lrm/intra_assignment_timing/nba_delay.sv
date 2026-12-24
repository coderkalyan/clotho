// A nonblocking delay takes the value at once and does not hold back the next statement.
module t;
  int q = 1, b = 2;
  initial begin
    q <= #5 b;
    $display("next t=%0d q=%0d", $time, q);
    b = 3;
    #4 $display("t=4 q=%0d", q);
    #2 $display("t=6 q=%0d", q);
  end
endmodule
