module top;
  int q [2][2][$];
  int d [2][2][];
  int t [$];
  int e [];
  int i, j;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++) begin
        q[i][j].push_back(5);
        d[i][j] = new[1];
      end
    i = 2;
    j = -1;
    t.push_back(6);
    t = q[0][i];
    $display("queue %0d", t.size());
    t.push_back(6);
    t = q[1][j];
    $display("queue %0d", t.size());
    e = new[2];
    e = d[0][i];
    $display("dynamic %0d", e.size());
    e = new[2];
    e = d[1][j];
    $display("dynamic %0d", e.size());
  end
endmodule
