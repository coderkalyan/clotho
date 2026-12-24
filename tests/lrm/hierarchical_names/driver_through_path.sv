// 23.6, 6.6.1: a driver attached through a path is resolved with the net's own drivers.
module leaf;
  wire [3:0] w;
  assign w = 4'bzz01;
endmodule

module sink(input wire [3:0] p);
  initial #2 $display("port %b", p);
endmodule

module top;
  leaf u();
  leaf other();
  assign u.w = 4'b10zz;
  sink s(u.w);

  initial begin
    #1;
    $display("both drivers %b", u.w);
    $display("other instance %b", other.w);
  end
endmodule
