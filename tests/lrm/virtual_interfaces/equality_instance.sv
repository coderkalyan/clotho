// Equality compares which instance is represented, not the contents. A handle
// can be compared with a handle or, on either side, with an instance.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, same, other;

  initial begin
    v = b;
    same = b;
    other = a;
    $display("handles %b %b %b %b", v == same, v == other, v != same, v != other);
    $display("instance right %b %b", v == a, v == b);
    $display("instance left %b %b", a == v, b == v);
    $display("instance != %b %b", v != a, v != b);
  end
endmodule
