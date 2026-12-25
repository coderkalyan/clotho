// 7.8.2: an integral expression is not a string index.
module top;
  int a[string];
  string s;
  int i;
  initial begin
    s = "k";
    a[i] = 1;
    $display("%0d", a.exists(s));
  end
endmodule
