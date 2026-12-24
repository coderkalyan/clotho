// One variable represents different instances at different times.
interface bus;
  int x = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    a.x = 1;
    b.x = 2;
    for (int i = 0; i < 2; i++) begin
      if (i == 0) v = a;
      else v = b;
      $display("read %0d", v.x);
      v.x = 10 + i;
    end
    $display("written %0d %0d", a.x, b.x);
  end
endmodule
