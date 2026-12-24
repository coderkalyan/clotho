// 6.18, 8.27: a forward declaration stands for the definition in its own scope, even
// where a type of that name is already visible from outside.
class X;
  int id = 1;
endclass

module t;
  typedef class X;

  class H;
    X x;
    function new();
      x = new;
    endfunction
  endclass

  class X;
    int id = 2;
  endclass

  H h = new;
  initial $display("%0d", h.x.id);
endmodule
