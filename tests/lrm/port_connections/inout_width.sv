// 23.3.3, 10.7: the sides of an inout port join from the least significant bit.
// The extra bits of the wider side join nothing, so they are neither padded nor
// driven.
module wide(inout wire [7:0] p);
endmodule

module narrow(inout wire [3:0] p);
  assign p = 4'b0101;
endmodule

module top;
  wire [3:0] n = 4'b1010;
  wire [7:0] w;
  wide a(n);
  narrow b(w);

  initial begin
    #1 $display("wider port %b", a.p);
    $display("wider net %b", w);
  end
endmodule
