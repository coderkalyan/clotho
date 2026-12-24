// force and release through a handle act on the represented instance.
interface bus;
  logic x = 0;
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
    #1 force v.x = 1;
    #1 b.x = 0;
    #1 $display("variable forced %b %b", a.x, b.x);
    release v.x;
    b.x = 0;
    #1 $display("variable released %b", b.x);
    force v.w = 1;
    #1 $display("net forced %b %b", a.w, b.w);
    release v.w;
    #1 $display("net released %b", b.w);
  end
endmodule
