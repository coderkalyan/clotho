// A handle declared outside every module can be initialized with an instance (25.9). The
// hierarchical name starts at the top (23.6).
interface bus;
  int n = 4;
endinterface

virtual interface bus v = top.b;

class item;
  static virtual bus s = top.c;
endclass

module top;
  bus b();
  bus c();
  initial begin
    item::s.n = 6;
    $display("%0d %0d", v.n, item::s.n);
    $display("%0d %0d", v == b, item::s == c);
  end
endmodule
