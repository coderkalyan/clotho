// "virtual interface bus" and "virtual bus" name the same type.
interface bus;
  int x = 0;
endinterface

module top;
  bus b();
  virtual interface bus v;
  virtual bus w;

  initial begin
    v = b;
    w = v;
    w.x = 3;
    $display("%0d", b.x);
  end
endmodule
