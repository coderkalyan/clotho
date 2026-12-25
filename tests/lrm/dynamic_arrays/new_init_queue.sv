// 7.5.1, 7.6: a queue is assignment compatible, so it can be the initialization expression.
module test;
  int q[$];
  int d[];
  initial begin
    q.push_back(4);
    q.push_back(5);
    d = new[3](q);
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
