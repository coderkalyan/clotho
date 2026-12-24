// A nonblocking assignment can wait for an edge that another one makes on the
// same member: a pulse within one time step (9.4.5, 10.4.2).
interface bus;
  logic p = 0;
  int rises = 0;
  always @(posedge p) rises++;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    v.p <= #1 1;
    v.p <= @(posedge v.p) 0;
    #2;
    $display("level %b %b", a.p, b.p);
    $display("rises %0d %0d", a.rises, b.rises);
  end
endmodule
