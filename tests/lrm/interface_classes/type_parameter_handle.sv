interface class I;
  pure virtual function int f();
endclass

class C implements I;
  virtual function int f();
    return 23;
  endfunction
endclass

class Holder #(type T = I);
  T h;
endclass

module top;
  C c;
  Holder#() holder;
  initial begin
    c = new;
    holder = new;
    holder.h = c;
    $display("%0d", holder.h.f());
  end
endmodule
