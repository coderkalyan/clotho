// null can be assigned and compared, and two null handles are equal.
interface bus;
  int x = 0;
endinterface

module top;
  bus b();
  virtual bus v, w;

  initial begin
    v = b;
    $display("bound %b %b %b", v == null, null == v, v != null);
    $display("bound and null %b", v == w);
    v = null;
    $display("cleared %b %b %b", v == null, null == v, v != null);
    $display("both null %b", v == w);
  end
endmodule
