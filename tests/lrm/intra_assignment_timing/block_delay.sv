// The value is taken first; the delay holds back the assignment and the next statement.
module t;
  int a = 1, b = 2;
  initial begin
    a = #5 b;
    $display("next t=%0d a=%0d", $time, a);
  end
  initial begin
    #2 b = 3;
    #2 $display("t=4 a=%0d", a);
  end
endmodule
