interface class I;
  pure virtual function int v();
endclass

class A implements I;
  rand int x;
  constraint cx { x == 5; }
  virtual function int v();
    return x;
  endfunction
endclass

class D extends A;
  rand int y;
  constraint cy { y == x + 1; }
  virtual function int v();
    return x * 10 + y;
  endfunction
endclass

module m #(int K = 0);
  class L implements I;
    rand int y;
    constraint cy { y == 10 + K; }
    virtual function int v();
      return y;
    endfunction
  endclass

  A a;
  D d;
  L l;
  I h;
  int ok;
  initial begin
    a = new;
    d = new;
    l = new;
    #K;
    h = a;
    ok = h.randomize();
    $display("%0d A: %0d %0d", K, ok, h.v());
    h = d;
    ok = h.randomize();
    $display("%0d D: %0d %0d", K, ok, h.v());
    h = l;
    ok = h.randomize();
    $display("%0d L: %0d %0d", K, ok, h.v());
  end
endmodule

module top;
  m #(1) m1();
  m #(2) m2();
endmodule
