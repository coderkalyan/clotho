// 8.8: the type named in a typed constructor call may be a specialization,
// which need not be the default one.
class C;
  virtual function void show();
    $display("C");
  endfunction
endclass

class E #(type T = int) extends C;
  T x;
  function new(T x_init);
    super.new();
    x = x_init;
  endfunction
  virtual function void show();
    $display("%0d bits, x %0d", $bits(x), x);
  endfunction
endclass

module top;
  C c;
  initial begin
    c = E #(.T(byte))::new(.x_init(5));
    c.show();
    c = E #()::new(6);
    c.show();
  end
endmodule
