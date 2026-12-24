// 11.4.1, 11.4.2: elements of a queue, also selected with $, and of a dynamic array are targets.
module top;
  int q[$];
  int d[];
  initial begin
    q = '{1, 2, 3};
    q[$] += 10;
    q[$-1]++;
    $display("q=%0d %0d %0d size=%0d", q[0], q[1], q[2], q.size());
    d = '{4, 5};
    d[1] <<= 2;
    $display("d=%0d %0d size=%0d", d[0], d[1], d.size());
  end
endmodule
