class Outer;
  interface class I;
    pure virtual function int f();
  endclass
  class C implements I;
    virtual function int f();
      return 11;
    endfunction
  endclass
endclass

module top;
  Outer::C c;
  Outer::I h;
  initial begin
    c = new;
    h = c;
    $display("%0d", h.f());
  end
endmodule
