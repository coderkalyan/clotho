interface class I;
  pure virtual function int v();
endclass

class A implements I;
  int n;
  function new(int n);
    this.n = n;
  endfunction
  virtual function int v();
    return n;
  endfunction
endclass

class B implements I;
  int n;
  function new(int n);
    this.n = n;
  endfunction
  virtual function int v();
    return n * 100;
  endfunction
endclass

class Keeper;
  I h;
endclass

typedef struct {
  I h;
} rec_t;

module top;
  I q[$];
  I aa[int];
  Keeper k;
  rec_t s;
  A a;
  B b;
  initial begin
    a = new(1);
    q.push_back(a);
    b = new(2);
    q.push_back(b);
    a = new(3);
    aa[7] = a;
    b = new(4);
    k = new;
    k.h = b;
    a = new(5);
    s.h = a;
    repeat (20) begin
      repeat (2000) begin
        a = new(-1);
        b = new(-2);
      end
      #1;
    end
    a = null;
    b = null;
    $display("queue: %0d %0d", q[0].v(), q[1].v());
    $display("associative array: %0d", aa[7].v());
    $display("property: %0d", k.h.v());
    $display("struct: %0d", s.h.v());
  end
endmodule
