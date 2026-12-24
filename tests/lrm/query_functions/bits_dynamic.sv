// 20.6.2, 6.24.3: a dynamically sized array has the bits of its current
// elements, and none when it is empty. Indices do not count.
module top;
  typedef int q_t[$];
  q_t      q;
  int      d[];
  shortint aa[byte];
  initial begin
    $display("empty queue %0d", $bits(q));
    $display("empty dynamic array %0d", $bits(d));
    $display("empty associative array %0d", $bits(aa));
    q = '{1, 2, 3};
    d = new[5];
    aa[7] = 1;
    aa[100] = 2;
    $display("queue %0d", $bits(q));
    $display("dynamic array %0d", $bits(d));
    $display("associative array %0d", $bits(aa));
    void'(q.pop_front());
    d.delete();
    $display("shorter queue %0d", $bits(q));
    $display("deleted dynamic array %0d", $bits(d));
  end
endmodule
