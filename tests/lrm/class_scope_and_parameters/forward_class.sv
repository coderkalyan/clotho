// 8.27: a forward declaration, here without the class keyword, lets two classes refer to
// each other: hold handles, construct objects, take arguments and read members.
module t;
  typedef C2;

  class C1;
    C2 c;
    int id = 1;
    function new();
      c = new(4);
    endfunction
    function int add(C2 other);
      return c.id + other.id;
    endfunction
  endclass

  class C2;
    C1 c;
    int id;
    function new(int i);
      id = i;
    endfunction
    function int back();
      return c.id;
    endfunction
  endclass

  C1 a = new;
  C2 b = new(20);
  initial begin
    a.c.c = a;
    $display("constructed %0d", a.c.id);
    $display("argument %0d", a.add(b));
    $display("back %0d", a.c.back());
  end
endmodule
