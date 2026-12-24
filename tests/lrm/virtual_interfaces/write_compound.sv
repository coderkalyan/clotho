// Assignment operators read and write the member of the represented instance.
interface bus;
  int n = 3;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    v.n += 5;
    $display("+= %0d", b.n);
    v.n++;
    $display("++ %0d", b.n);
    $display("other %0d", a.n);
  end
endmodule
