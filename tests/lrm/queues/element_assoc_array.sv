// 7.10: a queue can hold associative arrays, each with its own copy of the entries.
module top;
  typedef int map_t[string];
  map_t q[$];
  map_t m;

  initial begin
    m["a"] = 1;
    q.push_back(m);
    m["a"] = 2;
    m["b"] = 3;
    q.push_back(m);
    q[0]["c"] = 4;
    $display("%0d: entries %0d %0d", q.size(), q[0].num(), q[1].num());
    $display("%0d %0d %0d", q[0]["a"], q[0]["c"], q[1]["a"]);
    $display("source %0d", m.num());
  end
endmodule
