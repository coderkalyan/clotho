// assign and deassign through a handle act on the represented instance.
interface bus;
  logic x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    assign v.x = 1;
    #1 b.x = 0;
    #1 $display("assigned %b %b", a.x, b.x);
    deassign v.x;
    b.x = 0;
    #1 $display("deassigned %b", b.x);
  end
endmodule
