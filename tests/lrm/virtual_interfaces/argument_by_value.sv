// An input argument copies the handle, not the interface it represents.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus h;

  function automatic void f(virtual bus v);
    v.x = 1;
    v = b;
    v.x = 2;
  endfunction

  initial begin
    h = a;
    f(h);
    $display("caller %b", h == a);
    $display("members %0d %0d", a.x, b.x);
  end
endmodule
