// 7.12.2: the key may come from a function that sorts a variable of its own.
module top;
  int m[3][3] = '{'{9, 1, 8}, '{2, 7, 3}, '{4, 0, 5}};
  function automatic int median(int a, int b, int c);
    int t[3];
    t = '{a, b, c};
    t.sort();
    return t[1];
  endfunction
  initial begin
    m.sort(r) with (median(r[0], r[1], r[2]));
    foreach (m[i]) $display("row %0d: %0d %0d %0d", i, m[i][0], m[i][1], m[i][2]);
  end
endmodule
