// 25.7: a task declared extern in the interface is defined in one module, called in another.
interface bus;
  extern task read(input int a, output int d);
endinterface

module mem(bus p);
  int base;
  task p.read(input int a, output int d);
    #5 d = base + a;
  endtask
endmodule

module cpu(bus p);
  int d;
  int t;
  initial begin
    #1 p.read(3, d);
    t = $time;
  end
endmodule

module top;
  bus b0();
  bus b1();
  mem m0(.p(b0));
  mem m1(.p(b1));
  cpu c0(.p(b0));
  cpu c1(.p(b1));
  initial begin
    m0.base = 10;
    m1.base = 20;
    #10 $display("b0: %0d at %0d", c0.d, c0.t);
    $display("b1: %0d at %0d", c1.d, c1.t);
  end
endmodule
