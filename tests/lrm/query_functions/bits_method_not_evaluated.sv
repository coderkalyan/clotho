// 20.6.2: $bits does not evaluate its operand, so the method removes nothing.
module top;
  int q[$];
  initial begin
    q.push_back(1);
    $display("element %0d", $bits(q.pop_front()));
    $display("elements left %0d", q.size());
  end
endmodule
