// 6.5, 9.2.2.2, 10.6.2: by a ruling on 6.5, a variable declared as an input port and one
// written by always_comb can be forced. When released, the first returns to the value of
// the port and the second keeps the forced value until always_comb runs again.
module child (input var logic [3:0] p, input logic [3:0] a);
  logic [3:0] y;

  always_comb y = a;

  initial begin
    #1 force p = 4'd9;
    force y = 4'd9;
    #2 $display("forced, sources changed: port %0d, always_comb %0d", p, y);
    release p;
    release y;
    #1 $display("released: port %0d, always_comb %0d", p, y);
    #2 $display("source changed: always_comb %0d", y);
  end
endmodule

module top;
  logic [3:0] x = 4'd5;
  logic [3:0] a = 4'd2;

  child u (.p(x), .a(a));

  initial begin
    #2 x = 4'd6;
    a = 4'd3;
    #3 a = 4'd4;
  end
endmodule
