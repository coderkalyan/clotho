// An unparenthesized event name ends before the sign or parenthesis of the expression.
module t;
  event ev;
  int a, b = 3;
  initial begin
    a = @ev (b);
    $display("t=%0d a=%0d", $time, a);
    a = @ev -b;
    $display("t=%0d a=%0d", $time, a);
    a = repeat (2) @ev (b);
    $display("t=%0d a=%0d", $time, a);
  end
  initial
    repeat (4) begin
      #2;
      -> ev;
    end
endmodule
