// 4.6 b), 10.4.2, 9.4.5: updates through a handle and of plain variables have one order.
interface bus;
  logic s = 0;
endinterface

module top;
  bus b0 ();
  bus b1 ();
  virtual bus v = b0;
  virtual bus w = b1;
  logic a = 0;
  int x = 0, y = 0, z = 0;

  initial begin
    x <= @(posedge b0.s) 1;
    x <= @(posedge a) 2;
    #1 v.s <= 1;
    a <= 1;
    #1 $display("handle, variable %0d", x);

    b0.s = 0;
    a = 0;
    y <= @(posedge a) 1;
    y <= @(posedge b0.s) 2;
    #1 a <= 1;
    v.s <= 1;
    #1 $display("variable, handle %0d", y);

    b0.s = 0;
    z <= @(posedge b1.s) 1;
    z <= @(posedge b0.s) 2;
    #1 w.s <= 1;
    v.s <= 1;
    #1 $display("second instance, first instance %0d", z);
  end
endmodule
