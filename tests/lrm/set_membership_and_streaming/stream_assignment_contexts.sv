// Ruling on 11.4.14 with 10.8: a stream may be used wherever a value is copied into an object of known
// type, and follows the rules of assignment there, so a narrower stream is left-aligned.
module child(input logic [23:0] i, output logic [23:0] seen, output logic [15:0] o);
  assign seen = i;
  assign o = 16'h5678;
endmodule

module top;
  typedef struct {
    logic [23:0] first;
    byte second;
  } pair_t;
  localparam logic [23:0] P = {<<8{16'h1234}};
  logic [15:0] v = 16'h1234;
  logic [23:0] seen;
  logic [7:0] x, y;
  pair_t s;
  function automatic logic [23:0] argument(logic [23:0] value);
    return value;
  endfunction
  function automatic logic [23:0] result(logic [15:0] value);
    return {<<8{value}};
  endfunction
  child c(.i({<<8{v}}), .seen(seen), .o({>>{x, y}}));
  initial begin
    $display("typed parameter %h", P);
    $display("argument %h", argument({<<8{v}}));
    $display("return %h", result(v));
    s = '{{<<8{v}}, 8'h56};
    $display("assignment pattern %h %h", s.first, s.second);
    #1;
    $display("input port %h", seen);
    $display("output port %h %h", x, y);
  end
endmodule
