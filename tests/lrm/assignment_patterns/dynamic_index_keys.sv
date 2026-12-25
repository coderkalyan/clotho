// 10.9.1, 7.6: the pattern sets the size of a dynamic array or queue: the largest index key plus
// one. Type and default keys fill the elements that have no index key.
module top;
  int d [];
  int q [$];
  initial begin
    d = '{2:5, default:1};
    $display("index and default: size=%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    q = '{1:4, 0:3};
    $display("index: size=%0d: %0d %0d", q.size(), q[0], q[1]);
    d = '{1:9, int:2};
    $display("index and type: size=%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
