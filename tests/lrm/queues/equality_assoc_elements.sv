// 11.2.2, 11.4.5, 7.10: queues of associative arrays are compared by the entries of their
// elements.
module top;
  typedef int map_t[int];
  map_t m;
  map_t p[$], q[$];

  initial begin
    m[1] = 5;
    p.push_back(m);
    q.push_back(m);
    $display("same %b %b", p == q, p === q);
    q[0][1] = 6;
    $display("value %b %b", p == q, p === q);
  end
endmodule
