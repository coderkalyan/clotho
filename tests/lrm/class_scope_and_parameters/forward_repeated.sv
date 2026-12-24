// 6.18: a type can have several forward declarations, before and after its definition.
module t;
  typedef class C;
  typedef C;
  typedef class C;

  class H;
    C c;
  endclass

  class C;
    int v = 6;
  endclass

  typedef class C;
  typedef C;

  H h = new;
  C c = new;
  initial begin
    h.c = c;
    $display("%0d", h.c.v);
  end
endmodule
