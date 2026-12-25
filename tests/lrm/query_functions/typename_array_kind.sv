// 20.6.1 d, g, h: the dimension of a queue, dynamic or associative array is
// written as declared, whatever the array holds.
module top;
  int q[$];
  int d[];
  int ai[int];
  int as[string];
  initial begin
    q.push_back(1);
    $display("queue: %s", $typename(q));
    $display("dynamic: %s", $typename(d));
    $display("int index: %s", $typename(ai));
    $display("string index: %s", $typename(as));
  end
endmodule
