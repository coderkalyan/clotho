// 11.3.6: a continuous assignment can call a function whose own statements assign in expressions.
module child(input int i);
  initial #2 $display("i=%0d", i);
endmodule
module top;
  int a, b, c, y;
  function automatic int succ(int x);
    int t;
    if ((t = x) != 0) t++;
    return t;
  endfunction
  assign y = succ(a);
  child u (.i(a + b));
  initial begin
    a = 2;
    b = 3;
    #1 $display("y=%0d", y);
  end
endmodule
