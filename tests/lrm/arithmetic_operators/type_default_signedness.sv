// 11.4.3.1: byte, shortint, int, integer and longint are signed by default,
// other types unsigned; a declaration can say otherwise. The bits that extend
// an all-ones value to 72 bits show its sign.
module test;
  byte         v_byte     = 8'hff;
  shortint     v_shortint = 16'hffff;
  int          v_int      = 32'hffff_ffff;
  integer      v_integer  = 32'hffff_ffff;
  longint      v_longint  = 64'hffff_ffff_ffff_ffff;
  time         v_time     = 64'hffff_ffff_ffff_ffff;
  bit   [7:0]  v_bit      = 8'hff;
  logic [7:0]  v_logic    = 8'hff;
  reg   [7:0]  v_reg      = 8'hff;
  int unsigned v_uint     = 32'hffff_ffff;
  logic signed [7:0] v_slogic = 8'hff;
  wire         [7:0] n_wire   = 8'hff;
  wire signed  [7:0] n_swire  = 8'hff;
  logic [71:0] w;
  initial begin
    #1;
    w = v_byte;     $display("byte %h", w[71:64]);
    w = v_shortint; $display("shortint %h", w[71:64]);
    w = v_int;      $display("int %h", w[71:64]);
    w = v_integer;  $display("integer %h", w[71:64]);
    w = v_longint;  $display("longint %h", w[71:64]);
    w = v_time;     $display("time %h", w[71:64]);
    w = v_bit;      $display("bit %h", w[71:64]);
    w = v_logic;    $display("logic %h", w[71:64]);
    w = v_reg;      $display("reg %h", w[71:64]);
    w = v_uint;     $display("int unsigned %h", w[71:64]);
    w = v_slogic;   $display("logic signed %h", w[71:64]);
    w = n_wire;     $display("wire %h", w[71:64]);
    w = n_swire;    $display("wire signed %h", w[71:64]);
  end
endmodule
