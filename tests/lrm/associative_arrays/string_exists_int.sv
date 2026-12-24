// 7.9.3, 7.8.2: the index given to a method has the array's index type too.
module top;
  int a[string];
  string s;
  int i;
  initial begin
    s = "k";
    a[s] = 1;
    $display("%0d", a.exists(i));
  end
endmodule
