// 7.8: each element of an array of queues is a queue of its own.
module top;
  int q[string][$];
  int v;
  initial begin
    q["a"] = {1};
    q["b"] = {9};
    q["a"].push_back(2);
    v = q["a"].pop_front();
    $display("popped %0d", v);
    $display("a size %0d value %0d", q["a"].size(), q["a"][0]);
    $display("b size %0d value %0d", q["b"].size(), q["b"][0]);
  end
endmodule
