// A wait and an event control over a function's result follow what the function reads through
// a local handle (9.4.2, 9.4.3). The waiting top has an instance of its own, which the handle
// does not hold.
interface bus;
  int n = 0;
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1
);
  bus own();

  function automatic int get(int unused);
    virtual bus h = p::v;
    return h == null ? 0 : h.n;
  endfunction

  initial begin
    #10 wait (get(0) == 7);
    #T $display("%m level");
  end
  initial begin
    #10 @(get(0));
    #(T + 2) $display("%m event");
  end
endmodule

module a_top;
  user #(1) u();
endmodule

module m_top;
  bus b();
  initial begin
    p::v = b;
    #20 b.n = 7;
  end
endmodule

module z_top;
  user #(2) u();
endmodule
