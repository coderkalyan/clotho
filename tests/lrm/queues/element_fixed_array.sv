// 7.10, 7.4.4: int q[$][2] is a queue of arrays of 2 ints; int a[2][$] is an array
// of 2 queues, each with its own size.
module top;
  int q[$][2];
  int a[2][$];

  initial begin
    q.push_back('{1, 2});
    q.push_back('{3, 4});
    q.push_front('{5, 6});
    q[1][0] = 9;
    $write("queue of arrays %0d:", q.size());
    for (int i = 0; i < q.size(); i++) $write(" (%0d %0d)", q[i][0], q[i][1]);
    $write("\n");
    a[1].push_back(7);
    a[1].push_back(8);
    $display("array of queues %0d %0d: %0d %0d", a[0].size(), a[1].size(), a[1][0], a[1][1]);
  end
endmodule
