module top;
  int m [2][2] = '{'{1, 2}, '{3, 4}};
  int n [2][2] = '{'{1, 2}, '{3, 4}};
  initial begin
    $display("equal %b %b", m == n, m != n);
    n[1][1] = 5;
    $display("last differs %b %b", m == n, m != n);
    $display("rows %b %b", m[0] == n[0], m[1] == n[1]);
  end
endmodule
