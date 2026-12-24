// 25.3.2: a variable referenced through an interface port has ref access.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p);
  initial begin
    #1 p.v = 8'h5a;
    $display("instance sees %h", top.i.v);
    top.i.v = 8'h3c;
    $display("port sees %h", p.v);
  end
endmodule

module top;
  bus i();
  m u(.p(i));
endmodule
