// 8.7, 8.12: the implicit constructor evaluates the property initializers for
// each object, so each gets its own value and its own member object.
module top;
  int count;
  function int next_id();
    count = count + 1;
    return count;
  endfunction

  class Inner;
    int v = 5;
  endclass

  class C;
    int id = next_id();
    Inner h = new;
  endclass

  C a, b;
  initial begin
    a = new;
    b = new();
    $display("id %0d %0d", a.id, b.id);
    a.h.v = 6;
    $display("member %0d %0d", a.h.v, b.h.v);
  end
endmodule
