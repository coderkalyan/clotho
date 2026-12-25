module top;
  typedef int row_t [$];
  row_t m [$];
  row_t r;
  int d [];
  int f [2:1];
  initial begin
    r = '{1};
    d = '{2, 3};
    f = '{4, 5};
    m = {r, d, f};
    m = {m, r};
    $display("rows %0d", m.size());
    for (int i = 0; i < m.size(); i++) begin
      $write("row %0d:", i);
      for (int j = 0; j < m[i].size(); j++)
        $write(" %0d", m[i][j]);
      $write("\n");
    end
    $finish;
  end
endmodule
