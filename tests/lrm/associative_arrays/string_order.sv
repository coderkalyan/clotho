// 7.8.2: string indices are ordered lexicographically.
module top;
  int a[string];
  string s;
  initial begin
    a["b"] = 1;
    a["9"] = 2;
    a["ab"] = 3;
    a["B"] = 4;
    a["10"] = 5;
    a["a"] = 6;
    if (a.first(s))
      do $display("[%s] %0d", s, a[s]); while (a.next(s));
  end
endmodule
