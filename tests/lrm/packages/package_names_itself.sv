// 26.3, Table 26-1: inside p, p::name reaches an item of p that is already declared.
package p;
  parameter int W = 3;
  typedef logic [W-1:0] word_t;
  int x = 2;
  localparam int DOUBLE = p::W * 2;
  typedef p::word_t [3:0] quad_t;
  function automatic int get();
    int x = 9;
    return p::x;
  endfunction
endpackage

module top;
  initial begin
    $display("constant %0d", p::DOUBLE);
    $display("type %0d", $bits(p::quad_t));
    $display("variable %0d", p::get());
  end
endmodule
