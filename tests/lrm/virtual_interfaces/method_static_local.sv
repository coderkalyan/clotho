// 25.9, 13.3.2, 6.21: a task called only through virtual interfaces has one initialized
// static local in each interface instance.
interface bus;
  int last;

  task put(input int v);
    static int n = 100;
    n++;
    last = v + n;
  endtask
endinterface

module top;
  bus b0();
  bus b1();
  virtual bus v0 = b0, v1 = b1;

  initial begin
    v0.put(10);
    v0.put(20);
    v1.put(1000);
    $display("%0d %0d", b0.last, b1.last);
  end
endmodule
