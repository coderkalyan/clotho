// An ANSI port can be a generic interface, with or without a modport.
interface bus;
  logic [3:0] d;
  modport rd(input d);
endinterface

module m(interface i, interface.rd j, input wire en);
  initial begin
    #1;
    $display("%h %h %b", i.d, j.d, en);
  end
endmodule

module top;
  bus b1(), b2();
  m u(.i(b1), .j(b2), .en(1'b1));
  initial begin
    b1.d = 4'h9;
    b2.d = 4'h6;
  end
endmodule
