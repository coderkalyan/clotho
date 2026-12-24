// A blocking assignment evaluates the handle after its intra-assignment delay.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = a;
    fork
      v.x = #5 1;
      #2 v = b;
    join
    $display("%0d %0d", a.x, b.x);
  end
endmodule
