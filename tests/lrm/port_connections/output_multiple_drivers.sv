// 23.3.3.2: a net may have output variables and other sources as drivers. They
// are resolved bit by bit (Table 6-2), and a variable holding z drives nothing.
module child(input var logic [3:0] i, output logic [3:0] o);
  assign o = i;
endmodule

module top;
  logic [3:0] a = 4'b101z, b = 4'b11zz;
  wire [3:0] w;
  child ca(a, w);
  child cb(b, w);
  assign w = 4'bzzz0;

  initial begin
    #1 $display("%b", w);
    a = 4'bzzzz;
    #1 $display("%b", w);
  end
endmodule
