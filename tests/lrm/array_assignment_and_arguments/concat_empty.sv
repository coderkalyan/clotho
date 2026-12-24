module top;
  int none [$];
  int q [$];
  initial begin
    q = '{1, 2};
    q = {};
    $display("cleared: %0d", q.size());
    q = {none, 5, none};
    $display("one: %0d: %0d", q.size(), q[0]);
    q = {none};
    $display("nothing: %0d", q.size());
    $finish;
  end
endmodule
