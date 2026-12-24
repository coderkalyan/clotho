// The right-hand side of a procedural assign follows both the member and the
// handle.
interface bus;
  int y = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;
  int x;

  initial begin
    a.y = 1;
    b.y = 5;
    v = a;
    assign x = v.y;
    #1 a.y = 2;
    #1 $display("member changed %0d", x);
    v = b;
    #1 $display("handle changed %0d", x);
    a.y = 3;
    #1 $display("old instance changed %0d", x);
    b.y = 6;
    #1 $display("new instance changed %0d", x);
  end
endmodule
