// A net kind, a packed range, a data type or the name of one alone makes the first
// port ANSI. Its direction is then inout, so values pass both ways.
typedef logic [3:0] nib_t;

module by_kind(wire x, input wire en, input wire v);
  assign x = en ? v : 1'bz;
endmodule

module by_range([5:0] x, input wire en, input wire [5:0] v);
  assign x = en ? v : 6'bz;
endmodule

module by_type(integer x, input wire en, input wire [31:0] v);
  assign x = en ? v : 32'bz;
endmodule

module by_type_name(nib_t x, input wire en, input wire [3:0] v);
  assign x = en ? v : 4'bz;
endmodule

module top;
  logic outside, inside_en;
  wire w1;
  wire [5:0] w2;
  wire integer w3;
  wire nib_t w4;
  assign w1 = outside ? 1'b1 : 1'bz;
  assign w2 = outside ? 6'h2a : 6'bz;
  assign w3 = outside ? 32'hdeadbeef : 32'bz;
  assign w4 = outside ? 4'h9 : 4'bz;
  by_kind u1(w1, inside_en, 1'b0);
  by_range u2(w2, inside_en, 6'h15);
  by_type u3(w3, inside_en, 32'h12345678);
  by_type_name u4(w4, inside_en, 4'h6);
  initial begin
    outside = 1'b1;
    inside_en = 1'b0;
    #1;
    $display("in  kind %h, range %h, type %h, type name %h", u1.x, u2.x, u3.x, u4.x);
    outside = 1'b0;
    inside_en = 1'b1;
    #1;
    $display("out kind %h, range %h, type %h, type name %h", w1, w2, w3, w4);
  end
endmodule
