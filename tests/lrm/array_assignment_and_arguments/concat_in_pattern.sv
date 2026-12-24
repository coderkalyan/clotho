module top;
  typedef int row_t [$];
  row_t m [$];
  initial begin
    m = '{ {1}, row_t'{2, 3, 4}, {5, 6} };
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
