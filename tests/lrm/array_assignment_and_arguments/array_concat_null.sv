// 10.10: null, which has no type of its own, is still an item if the target's elements are class handles.
module top;
  class C;
    int id = 7;
  endclass
  C o;
  C q [$];
  initial begin
    o = new;
    q = {null, o};
    $display("%0d: %b %0d", q.size(), q[0] == null, q[1].id);
  end
endmodule
