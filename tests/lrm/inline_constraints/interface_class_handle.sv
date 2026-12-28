// An inline block is legal through an interface class handle. The members of the object are
// not visible in it, so x is the caller's variable, and the constraints of the object apply
// (8.26.9, 18.7).
module t;
  interface class HasValue;
    pure virtual function int value();
  endclass

  class C implements HasValue;
    rand bit [15:0] x;
    constraint fixed { x == 900; }

    virtual function int value();
      return x;
    endfunction
  endclass

  C c;
  HasValue h;
  int x = 5;
  int ret;

  initial begin
    c = new;
    h = c;
    ret = h.randomize() with { x == 5; };
    $display("caller's value: %0d, %0d", ret, h.value());
    ret = h.randomize() with { x == 900; };
    $display("object's value: %0d", ret);
  end
endmodule
