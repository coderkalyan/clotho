// 25.8, 25.10, 6.18: types and sizes seen through a port follow each instance's parameters.
interface box #(parameter type T = byte, parameter int N = 2);
  typedef T elem_t;
  T d [N];
endinterface

module m(interface p);
  typedef p.elem_t my_elem_t;
  my_elem_t x;
  int total;
  initial begin
    #1 x = '1;
    total = $bits(p.d);
  end
endmodule

module top;
  box i();
  box #(.N(3), .T(shortint)) j();
  m a(.p(i));
  m b(.p(j));
  initial begin
    #2 $display("default: bits=%0d x=%h total=%0d", $bits(a.x), a.x, a.total);
    $display("override: bits=%0d x=%h total=%0d", $bits(b.x), b.x, b.total);
  end
endmodule
