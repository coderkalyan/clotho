// Elements that are queues keep their own sizes and are copied into the result (7.12.1).
module top;
  typedef int list_t[$];
  list_t q[$] = '{'{1, 2}, '{4, 5, 6}, '{3}};
  list_t r[$];
  initial begin
    r = q.find(x) with (x.size() == 3);
    $display("size %0d inner %0d last %0d", r.size(), r[0].size(), r[0][2]);
    r[0].push_back(7);
    $display("source %0d", q[1].size());
  end
endmodule
