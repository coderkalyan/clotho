// 8.25, 8.9, 6.8: naming a specialization makes it a concrete type, whose static
// properties are initialized once, before any initial procedure. The generic class
// itself has none. The sum of the K values shows which specializations were initialized;
// nothing else in the design refers to R#(2) and R#(8).
package p;
  int calls;
  int sum;
  function automatic int stamp(int k);
    calls++;
    sum += k;
    return k * 100;
  endfunction

  class R #(int K = 0, type T = int);
    static int v = stamp(K);
  endclass

  class User1;
    typedef R#(1) r_t;
  endclass
  class User2;
    typedef R#(2) r_t;
  endclass
  class Derived extends R#(8);
  endclass
endpackage

module t;
  class L;
  endclass
  typedef p::R#(4, L) r4_t;

  initial begin
    $display("start: calls %0d sum %0d", p::calls, p::sum);
    $display("values %0d %0d", p::User1::r_t::v, r4_t::v);
    $display("after: calls %0d", p::calls);
  end
endmodule
