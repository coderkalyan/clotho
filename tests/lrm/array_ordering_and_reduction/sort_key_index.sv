// 7.12.2, 7.12.4: the key may come from the element's declared index in the array being sorted.
module top;
  int weight[3:5] = '{30, 10, 20};
  string s[3:5] = '{"a", "b", "c"};
  initial begin
    s.sort(x) with (weight[x.index]);
    $display("%s %s %s", s[3], s[4], s[5]);
  end
endmodule
