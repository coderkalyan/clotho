// 35.5.2, 35.5.3: a result of a pure function is reused only for the same argument values;
// a context function is called like any other.
module t;
  import "DPI-C" pure function int abs(input int a);
  import "DPI-C" context function int toupper(input int c);
  int x = -3;
  int y;
  int a, first, second, total;
  assign y = abs(x);
  initial begin
    for (int i = -2; i <= 2; i++) total += abs(i);
    $display("loop %0d", total);
    a = -4;
    first = abs(a);
    a = 9;
    second = abs(a);
    $display("variable %0d %0d", first, second);
    #1 $display("assign %0d", y);
    x = -8;
    #1 $display("assign %0d", y);
    $display("context %0d %0d", toupper(97), toupper(49));
  end
endmodule
