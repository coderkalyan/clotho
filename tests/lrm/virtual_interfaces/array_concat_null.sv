// null is an element in an unpacked array concatenation of virtual interfaces.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus va, vb;
  virtual bus d[];

  initial begin
    va = a;
    vb = b;
    d = {va, null, vb};
    $display("%0d", d.size());
    $display("%b %b %b", d[0] == a, d[1] == null, d[2] == b);
  end
endmodule
