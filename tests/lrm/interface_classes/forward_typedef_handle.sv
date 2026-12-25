typedef interface class I;

class Holder;
  I h;
endclass

interface class I;
  pure virtual function int f();
endclass

class C implements I;
  virtual function int f();
    return 17;
  endfunction
endclass

module top;
  Holder holder;
  C c;
  initial begin
    holder = new;
    c = new;
    holder.h = c;
    $display("%0d", holder.h.f());
  end
endmodule
