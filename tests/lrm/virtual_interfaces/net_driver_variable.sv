// A net is read through a handle, and driven by way of a variable that drives it.
interface bus;
  logic drv = 0;
  wire w;
  assign w = drv;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    #1 $display("%b", v.w);
    v.drv = 1;
    #1 $display("%b", v.w);
    v = a;
    $display("%b", v.w);
  end
endmodule
