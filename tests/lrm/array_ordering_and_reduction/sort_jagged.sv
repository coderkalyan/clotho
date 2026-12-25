// 7.12.2: elements that are queues of different sizes are ordered by the key and move whole.
module top;
  typedef int row_t[$];
  row_t q[$];
  initial begin
    q.push_back('{1, 2, 3});
    q.push_back('{4});
    q.push_back('{5, 6});
    q.sort() with (item.size());
    for (int i = 0; i < q.size(); i++) begin
      $write("row %0d:", i);
      for (int j = 0; j < q[i].size(); j++) $write(" %0d", q[i][j]);
      $display;
    end
  end
endmodule
