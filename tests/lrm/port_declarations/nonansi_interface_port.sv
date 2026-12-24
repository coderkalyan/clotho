// A non-ANSI port can be declared as an interface, with or without a modport.
interface bus;
  logic [3:0] d;
  modport rd(input d);
endinterface

module m(b, c);
  bus b;
  bus.rd c;
  initial begin
    #1;
    $display("%h %h", b.d, c.d);
  end
endmodule

module top;
  bus i1(), i2();
  m u(i1, i2);
  initial begin
    i1.d = 4'h9;
    i2.d = 4'h6;
  end
endmodule
