// A lone name after an interface port is another port of that interface.
interface bus;
  int v;
endinterface

module m(bus a, b);
  initial begin
    #1;
    $display("%0d %0d", a.v, b.v);
  end
endmodule

module top;
  bus i1(), i2();
  m u(i1, i2);
  initial begin
    i1.v = 3;
    i2.v = 4;
  end
endmodule
