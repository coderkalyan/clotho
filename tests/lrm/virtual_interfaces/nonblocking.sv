// Nonblocking assignments through handles and by name update the member of
// their own instance later, in the order executed (4.6 b, 10.4.2).
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, w;

  initial begin
    v = a;
    w = b;
    v.x <= 1;
    w.x <= 2;
    a.x <= 3;
    w.x = 9;
    $display("before %0d %0d", a.x, b.x);
    #1 $display("after %0d %0d", a.x, b.x);
  end
endmodule
