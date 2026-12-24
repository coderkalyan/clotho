// An associative array holds handles as its elements.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus m[string];

  initial begin
    m["one"] = a;
    m["two"] = b;
    m["two"].x = 2;
    m["one"].x = 1;
    foreach (m[k]) $display("%s %0d", k, m[k].x);
    $display("%0d %0d", a.x, b.x);
  end
endmodule
