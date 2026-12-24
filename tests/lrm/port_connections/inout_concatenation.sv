// 23.3.3.3: an inout can be connected to a concatenation of nets, here a scalar
// and a part-select, and conducts both ways through each of them.
module child(inout wire [2:0] p, input en);
  assign p = en ? 3'b101 : 3'bzzz;
endmodule

module top;
  logic en = 1'b1;
  wire a;
  wire [3:0] b;
  assign a = en ? 1'bz : 1'b0;
  assign b[2:1] = en ? 2'bzz : 2'b10;
  child c({a, b[2:1]}, en);

  initial begin
    #1 $display("inside drives %b %b", a, b);
    en = 1'b0;
    #1 $display("outside drives %b", c.p);
  end
endmodule
