// Members reached through handles can form a concatenation on the left-hand side.
interface bus;
  logic [3:0] hi = 0, lo = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, w;

  initial begin
    v = a;
    w = b;
    {v.hi, w.lo} = 8'hA5;
    $display("%h%h %h%h", a.hi, a.lo, b.hi, b.lo);
  end
endmodule
