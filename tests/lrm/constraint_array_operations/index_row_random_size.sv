// The size of each row is chosen in the call, before the elements and the index (18.4, 18.5.7.2).
// The reduction covers the selected row with its new size. Before each call the rows have 5
// elements.
module t;
  class C;
    rand bit y;
    rand bit [3:0] n;
    rand bit [1:0] m[2][];
    constraint size { foreach (m[i]) m[i].size() inside {[1:3]}; }
    constraint reduction { n == m[y].sum() with (4'(item)); }
  endclass

  C c;
  bit failed, wrong;
  bit seen[6];
  bit [3:0] sum;

  initial begin
    c = new;
    repeat (500) begin
      c.m[0] = new[5];
      c.m[1] = new[5];
      if (c.randomize() != 1) failed = 1;
      sum = 0;
      for (int j = 0; j < c.m[c.y].size(); j++) sum += c.m[c.y][j];
      if (c.n != sum) wrong = 1;
      if (c.m[c.y].size() < 6) seen[c.m[c.y].size()] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong sum: %0d", wrong);
    $write("sizes of the selected row:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
