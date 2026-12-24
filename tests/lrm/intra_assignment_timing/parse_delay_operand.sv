// An unparenthesized delay ends before the sign or parenthesis that starts the expression.
module t;
  int a, q, b = 3, d = 2;
  initial begin
    a = #2 -b;
    $display("t=%0d a=%0d", $time, a);
    a = #d (b);
    $display("t=%0d a=%0d", $time, a);
    a = #d -b;
    $display("t=%0d a=%0d", $time, a);
    q <= #d -b;
    #3 $display("t=%0d q=%0d", $time, q);
  end
endmodule
