interface class I #(int K = 1);
  pure virtual function int f(int a = K);
endclass

class C implements I#(7);
  localparam int K = 99;
  virtual function int f(int a = 3 + 4);
    return a;
  endfunction
endclass

module top;
  localparam int K = 50;
  C c;
  I#(7) i;
  initial begin
    c = new;
    i = c;
    $display("interface default: %0d", i.f());
    $display("class default: %0d", c.f());
    $display("given: %0d", i.f(2));
  end
endmodule
