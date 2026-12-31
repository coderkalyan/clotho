// A call through a handle runs the subroutine of the instance it holds, which can be under
// another top-level module (25.9), whether or not the caller's top has an instance too.
interface bus;
  int n = 0;

  function int add(int k);
    n += k;
    return n;
  endfunction

  task put(int k);
    #1 n = k;
  endtask
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1,
    parameter bit OWN = 0
);
  if (OWN) begin : g
    bus own();
  end
  initial begin
    #T $display("add %0d", p::v.add(T));
    p::v.put(T + 5);
    $display("put %0d", p::v.n);
  end
endmodule

module a_top;
  user #(10) u();
endmodule

module b_top;
  user #(13, 1) u();
endmodule

module m_top;
  bus b();
  bus other();
  initial begin
    p::v = b;
    #30 $display("other %0d", other.n);
  end
endmodule

module z_top;
  user #(20, 1) u();
endmodule
