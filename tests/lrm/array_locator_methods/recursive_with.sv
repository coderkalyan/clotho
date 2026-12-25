// Each active call has its own iterator, also when the with expression reaches the
// same call again (7.12, 13.4.2).
class Node;
  int id;
  Node kids[$];

  function new(int n);
    id = n;
  endfunction

  // Number of children with a positive id whose own count is 0.
  function int count();
    return kids.find(k) with (k.count() == 0 && k.id > 0).size();
  endfunction
endclass

module top;
  Node root, a, b, c;
  initial begin
    root = new(1);
    a = new(7);
    b = new(-8);
    c = new(4);
    a.kids.push_back(b);
    root.kids.push_back(a);
    root.kids.push_back(c);
    $display("count %0d", root.count());
  end
endmodule
