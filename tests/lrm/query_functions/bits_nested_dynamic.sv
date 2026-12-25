// 20.6.2, 6.24.3: bit-stream types nest, and every element counts with its
// own current size.
module top;
  struct {
    byte b;
    int  q[$];
  } s;
  int    a[3][];
  string names[$];
  initial begin
    $display("struct, empty queue %0d", $bits(s));
    s.q.push_back(1);
    s.q.push_back(2);
    $display("struct, two elements %0d", $bits(s));
    a[0] = new[1];
    a[2] = new[4];
    $display("uneven rows %0d", $bits(a));
    names.push_back("a");
    names.push_back("bcd");
    $display("queue of strings %0d", $bits(names));
  end
endmodule
