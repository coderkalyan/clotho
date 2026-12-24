// 8.8, 8.12: the source of a shallow copy is any expression that gives a
// handle, and the copy may initialize a declaration.
class C;
  int x;
  C next;
  function new(int x);
    this.x = x;
  endfunction
  function C clone();
    C c;
    c = new this;
    c.x = c.x + 1;
    return c;
  endfunction
  function C me();
    return this;
  endfunction
endclass

module top;
  C a, b;
  C arr[2];

  function automatic void declared();
    C c = new a;
    c.x = c.x + 5;
    $display("declaration %0d", c.x);
  endfunction

  initial begin
    a = new(10);
    a.next = new(20);
    arr[1] = new(30);
    b = a.clone();
    $display("this %0d", b.x);
    b = new a.next;
    b.x = b.x + 2;
    $display("property %0d", b.x);
    b = new arr[1];
    b.x = b.x + 3;
    $display("element %0d", b.x);
    b = new a.me();
    b.x = b.x + 4;
    $display("function %0d", b.x);
    declared();
    $display("originals %0d %0d %0d", a.x, a.next.x, arr[1].x);
  end
endmodule
