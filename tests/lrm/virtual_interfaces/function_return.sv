// A function can return a virtual interface, from an instance or null.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  function automatic virtual bus pick(int n);
    if (n == 0) return a;
    if (n == 1) return b;
    return null;
  endfunction

  initial begin
    v = pick(0);
    v.x = 1;
    v = pick(1);
    v.x = 2;
    $display("%0d %0d", a.x, b.x);
    v = pick(2);
    $display("%b", v == null);
  end
endmodule
