// 8.7: the target of the assignment determines the type constructed, also when
// it is an array element, a structure member or a property.
class C;
  int x;
  C next;
  function new(int x);
    this.x = x;
  endfunction
endclass

class D;
  int x = -1;
  C c;
endclass

module top;
  C fixed[2];
  C dyn[];
  C q[$];
  C aa[string];
  struct { int n; C h; } s;
  D d;
  initial begin
    fixed[1] = new(1);
    dyn = new[3];
    dyn[1] = new(2);
    q.push_back(null);
    q[0] = new(3);
    aa["k"] = new(4);
    s.h = new(5);
    d = new;
    d.c = new(6);
    d.c.next = new(7);
    $display("fixed %0d", fixed[1].x);
    $display("dynamic %0d, others null %0d %0d", dyn[1].x, dyn[0] == null, dyn[2] == null);
    $display("queue %0d", q[0].x);
    $display("associative %0d", aa["k"].x);
    $display("struct %0d", s.h.x);
    $display("property %0d %0d %0d", d.x, d.c.x, d.c.next.x);
  end
endmodule
