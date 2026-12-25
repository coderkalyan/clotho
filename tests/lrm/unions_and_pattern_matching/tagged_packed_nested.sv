module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  typedef union tagged packed {
    struct packed { bit [4:0] reg1, reg2, regd; } Add;
    union tagged packed {
      bit [9:0] JmpU;
      struct packed { bit [1:0] cc; bit [9:0] addr; } JmpC;
    } Jmp;
  } instr_t;
  vint_t p;
  instr_t i;
  logic [32:0] w;
  logic [15:0] v;

  initial begin
    p = tagged Valid 32'sh40000001;
    w = p;
    $display("Valid %b %h", w[32], w[31:0]);
    p = tagged Invalid;
    w = p;
    $display("Invalid %b", w[32]);
    $display("bits %0d", $bits(instr_t));
    i = tagged Add '{5'b11111, 5'b00000, 5'b10101};
    v = i;
    $display("Add %b %b", v[15], v[14:0]);
    i = tagged Jmp (tagged JmpU 10'h2a5);
    v = i;
    $display("JmpU %b %b %h", v[15], v[12], v[9:0]);
    i = tagged Jmp (tagged JmpC '{2'b10, 10'h155});
    v = i;
    $display("JmpC %b %b %b %h", v[15], v[12], v[11:10], v[9:0]);
  end
endmodule
