module t;
  class B;
  endclass
  class D extends B;
  endclass
  class U;
  endclass
  B b;
  D d, d2;
  U u;
  logic one = 1'b1;
  initial begin
    $display("%b", b == d);
    $display("%b", b == null);
    $display("%b", u == null);
    $display("%b", (b == null) && one);
    $display("%b", (one ? b : d) == null);
    $display("%b", (one ? b : null) == null);
    d = one ? d2 : d;
    $display("%b", d == null);
    $display("%0d", b != null ? 1 : 2);
  end
endmodule
