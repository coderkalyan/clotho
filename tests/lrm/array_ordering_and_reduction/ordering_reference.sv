// 7.12.2, 13.5.2: the ordering methods do not outdate a reference; it keeps its position.
module top;
  int q[$] = '{3, 1, 2};
  int d[] = '{6, 4, 5};
  task automatic through_queue(ref int r);
    q.sort();
    $display("queue sort: %0d", r);
    r = 9;
    $display("queue write: %0d %0d %0d", q[0], q[1], q[2]);
    q.reverse();
    $display("queue reverse: %0d", r);
  endtask
  task automatic through_dynamic(ref int r);
    d.sort();
    $display("dynamic sort: %0d", r);
  endtask
  initial begin
    through_queue(q[0]);
    through_dynamic(d[0]);
  end
endmodule
