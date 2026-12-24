// A port with a data type and no direction after an interface port has no direction to
// inherit. Like a first port it is an inout net, so values pass both ways.
interface bus;
  int v;
endinterface

module m(bus a, logic b, input wire en);
  assign b = en ? 1'b0 : 1'bz;
endmodule

module top;
  logic en;
  wire w;
  bus i();
  assign w = en ? 1'bz : 1'b1;
  m u(i, w, en);
  initial begin
    en = 1'b0;
    #1;
    $display("in %b", u.b);
    en = 1'b1;
    #1;
    $display("out %b", w);
  end
endmodule
